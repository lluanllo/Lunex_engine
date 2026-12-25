// Linked prefabs: what a copy changed, and the copy brought up to a newer prefab
#include "../Suite.h"
#include "stpch.h"
#include "Asset/PrefabMerge.h"

#include <cstdio>
#include <string>

namespace Suite_PrefabMerge {

	using namespace Lunex;
	using namespace Lunex::PrefabMerge;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	// IDs as large as the engine's (smaller numbers are never remapped)
	constexpr uint64_t kRoot = 900000000000001ull, kArm = 900000000000002ull, kHand = 900000000000003ull;
	constexpr uint64_t kA = 500000000000001ull, kB = 600000000000001ull;

	YAML::Node Entity(uint64_t id, const std::string& name, uint64_t parent, const std::vector<uint64_t>& children, const std::string& extra = "") {
		std::string text = "Entity: " + std::to_string(id) + "\nTagComponent: {Tag: " + name + "}\n"
			"TransformComponent: {Translation: [0, 0, 0], Rotation: [0, 0, 0], Scale: [1, 1, 1]}\n";
		if (parent || !children.empty()) {
			text += "RelationshipComponent: {ParentID: " + std::to_string(parent) + ", ChildrenIDs: [";
			for (size_t i = 0; i < children.size(); i++) text += (i ? ", " : "") + std::to_string(children[i]);
			text += "]}\n";
		}
		return YAML::Load(text + extra);
	}

	// A root with a light and an arm that aims at the root; the arm holds nothing
	PrefabData Make() {
		PrefabData data;
		data.Root = kRoot;
		data.Entities.push_back(Entity(kRoot, "Turret", 0, { kArm }, "LightComponent: {Intensity: 2.0, Color: [1, 1, 1], Range: 10}\n"));
		data.Entities.push_back(Entity(kArm, "Arm", kRoot, {}, "JointComponent: {Other: " + std::to_string(kRoot) + "}\n"));
		return data;
	}

	// A copy as the editor places it: the prefab with its own IDs, linked
	Nodes Place(const PrefabData& prefab, uint64_t root) {
		Nodes scene;
		uint64_t next = root;
		std::unordered_map<uint64_t, uint64_t> ids;
		for (const YAML::Node& node : prefab.Entities) ids[node["Entity"].as<uint64_t>()] = next++;
		for (const YAML::Node& node : prefab.Entities) {
			std::string text = YAML::Dump(node);
			for (const auto& [from, to] : ids) {
				const std::string a = std::to_string(from), b = std::to_string(to);
				for (size_t p = text.find(a); p != std::string::npos; p = text.find(a, p)) text.replace(p, a.size(), b);
			}
			YAML::Node copy = YAML::Load(text);
			const uint64_t source = node["Entity"].as<uint64_t>();
			copy["PrefabLinkComponent"]["Prefab"] = source == prefab.Root ? "Prefabs/Turret.luprefab" : "";
			copy["PrefabLinkComponent"]["Source"] = SourceOf(source);
			scene.push_back(copy);
		}
		return scene;
	}

	YAML::Node Find(const Nodes& nodes, uint64_t id) {
		for (const YAML::Node& node : nodes) if (node["Entity"].as<uint64_t>() == id) return node;
		return YAML::Node(YAML::NodeType::Undefined);
	}
	bool Has(const Paths& paths, const std::string& path) {
		for (const std::string& p : paths) if (p == path) return true;
		return false;
	}
	uint64_t s_Next = 700000000000000ull;
	uint64_t NewIDs() { return ++s_Next; }
	// What the editor does when it saves, then what loading does with a newer prefab
	void Follow(Nodes& scene, uint64_t root, const PrefabData& before, const PrefabData& after) {
		Store(scene, root, ChangesOf(scene, root, before));
		SyncCopy(scene, root, after, NewIDs);
	}

	int RunSuite() {
		const PrefabData base = Make();

		// Nothing changed (references between the entities follow their IDs)
		Nodes scene = Place(base, kA);
		CopyChanges changes = ChangesOf(scene, kA, base);
		Check(changes.Entities[kA].empty() && changes.Entities[kA + 1].empty() && changes.Removed.empty(), "a new copy has no changes");

		// Name and place of the root are the copy's; float text is not a change
		scene[0]["TagComponent"]["Tag"] = "Turret (2)";
		scene[0]["TransformComponent"]["Translation"] = YAML::Load("[5, 0, 2]");
		scene[0]["TransformComponent"]["Rotation"] = YAML::Load("[0, 1.5, 0]");
		scene[0]["LightComponent"]["Intensity"] = "2.0000001";
		Check(ChangesOf(scene, kA, base).Entities[kA].empty(), "root place, root name and float text are not changes");

		// One field changed here, another one in the prefab
		scene[0]["LightComponent"]["Range"] = 25;
		changes = ChangesOf(scene, kA, base);
		Check(changes.Entities[kA] == Paths{ "LightComponent/Range" }, "a changed field");
		{
			// One entity compared alone, with only the outline of the others
			const auto outline = [&](size_t whole) {
				Nodes nodes;
				for (size_t i = 0; i < scene.size(); i++) {
					YAML::Node node = YAML::Clone(scene[i]);
					if (i != whole) for (const char* key : { "TagComponent", "TransformComponent", "LightComponent" }) node.remove(key);
					nodes.push_back(node);
				}
				return nodes;
			};
			const CopyChanges first = ChangesOf(outline(0), kA, base, kA), second = ChangesOf(outline(1), kA, base, kA + 1);
			Check(first.Entities.size() == 1 && first.Entities.at(kA) == changes.Entities[kA] && first.Removed == changes.Removed, "the same changes for one entity alone");
			Check(second.Entities.size() == 1 && second.Entities.at(kA + 1) == changes.Entities[kA + 1], "also for one that is not the root");
		}
		PrefabData newer = Make();
		newer.Entities[0]["LightComponent"]["Intensity"] = "7.0";
		newer.Entities[0]["TagComponent"]["Tag"] = "Cannon";
		Follow(scene, kA, base, newer);
		Check(Find(scene, kA)["LightComponent"]["Range"].as<int>() == 25 && Find(scene, kA)["LightComponent"]["Intensity"].as<float>() == 7.0f, "both changes meet");
		Check(Find(scene, kA)["TagComponent"]["Tag"].as<std::string>() == "Turret (2)" && Find(scene, kA)["TransformComponent"]["Translation"][0].as<int>() == 5, "the root keeps its name and place");

		// The same field in both: the copy wins, and keeps winning
		PrefabData third = Make();
		third.Entities[0]["LightComponent"]["Range"] = 99;
		Follow(scene, kA, newer, third);
		Check(Find(scene, kA)["LightComponent"]["Range"].as<int>() == 25, "the copy wins");
		Follow(scene, kA, third, third);
		Check(Find(scene, kA)["LightComponent"]["Range"].as<int>() == 25 && Has(ChangesOf(scene, kA, third).Entities[kA], "LightComponent/Range"), "a second synchronisation keeps the change");

		// Components added and removed on each side
		scene = Place(base, kA);
		scene[0].remove("LightComponent");
		scene[1]["HiddenComponent"]["Hidden"] = true;
		newer = Make();
		newer.Entities[0]["AudioSourceComponent"]["Clip"] = "hum.wav";
		newer.Entities[1].remove("JointComponent");
		Follow(scene, kA, base, newer);
		Check(!Find(scene, kA)["LightComponent"] && Find(scene, kA)["AudioSourceComponent"], "removed here stays removed, added there arrives");
		Check(Find(scene, kA + 1)["HiddenComponent"] && !Find(scene, kA + 1)["JointComponent"], "added here stays, removed there goes");

		// An entity added in the prefab arrives, with its references; one removed there goes, what the user added stays
		scene = Place(base, kA);
		scene.push_back(Entity(kB, "Mine", kA + 1, {}));
		scene[1]["RelationshipComponent"]["ChildrenIDs"] = YAML::Load("[" + std::to_string(kB) + "]");
		newer = Make();
		newer.Entities[0]["RelationshipComponent"]["ChildrenIDs"] = YAML::Load("[" + std::to_string(kArm) + ", " + std::to_string(kHand) + "]");
		newer.Entities.push_back(Entity(kHand, "Hand", kRoot, {}, "JointComponent: {Other: " + std::to_string(kArm) + "}\n"));
		Follow(scene, kA, base, newer);
		Check(scene.size() == 4, "an entity added in the prefab arrives");
		const YAML::Node hand = scene.back();
		Check(hand["JointComponent"]["Other"].as<uint64_t>() == kA + 1 && hand["RelationshipComponent"]["ParentID"].as<uint64_t>() == kA, "its references and parent are the copy's");
		Check(Find(scene, kB) && Find(scene, kA)["RelationshipComponent"]["ChildrenIDs"].size() == 2, "the user's child survives");

		PrefabData without = Make();
		without.Entities.pop_back();
		without.Entities[0].remove("RelationshipComponent");
		scene = Place(base, kA);
		scene.push_back(Entity(kB, "Mine", kA + 1, {}));
		scene[1]["RelationshipComponent"]["ChildrenIDs"] = YAML::Load("[" + std::to_string(kB) + "]");
		Follow(scene, kA, base, without);
		Check(!Find(scene, kA + 1) && Find(scene, kB)["RelationshipComponent"]["ParentID"].as<uint64_t>() == kA, "removed in the prefab: the user's child moves up");

		// Deleted from the copy: stays deleted
		scene = Place(base, kA);
		scene.pop_back();
		scene[0].remove("RelationshipComponent");
		changes = ChangesOf(scene, kA, base);
		Check(changes.Removed == Paths{ SourceOf(kArm) }, "a deleted entity is remembered");
		Follow(scene, kA, base, base);
		Check(scene.size() == 1, "and does not come back");

		// A parent changed in the prefab is followed
		PrefabData three = Make();
		three.Entities.push_back(Entity(kHand, "Hand", kRoot, {}));
		PrefabData moved = Make();
		moved.Entities.push_back(Entity(kHand, "Hand", kArm, {}));
		scene = Place(three, kA);
		scene[0]["RelationshipComponent"]["ChildrenIDs"] = YAML::Load("[" + std::to_string(kA + 1) + ", " + std::to_string(kA + 2) + "]");
		Follow(scene, kA, three, moved);
		Check(Find(scene, kA + 2)["RelationshipComponent"]["ParentID"].as<uint64_t>() == kA + 1, "a new parent in the prefab is followed");

		// Apply one change, then all of them
		scene = Place(base, kA);
		scene[0]["LightComponent"]["Range"] = 30;
		scene[0]["LightComponent"]["Intensity"] = "4.5";
		PrefabData applied = Make();
		Check(ApplyOne(scene, kA, applied, kA, "LightComponent/Range"), "one change applies");
		Check(applied.Entities[0]["LightComponent"]["Range"].as<int>() == 30 && applied.Entities[0]["LightComponent"]["Intensity"].as<float>() == 2.0f, "and only that one");
		scene.push_back(Entity(kB, "Mine", kA, {}));
		scene[0]["RelationshipComponent"]["ChildrenIDs"] = YAML::Load("[" + std::to_string(kA + 1) + ", " + std::to_string(kB) + "]");
		const PrefabData all = ApplyAll(scene, kA, base, NewIDs);
		Check(all.Entities.size() == 3 && all.Entities[0]["LightComponent"]["Intensity"].as<float>() == 4.5f && all.Entities[0]["TagComponent"]["Tag"].as<std::string>() == "Turret", "apply all");
		Check(Find(scene, kB)["PrefabLinkComponent"] && ChangesOf(scene, kA, all).Entities[kA].empty() && ChangesOf(scene, kA, all).Entities[kB].empty(), "what the user added is linked");

		printf("PrefabMerge: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

}

static LunexTests::Registrar s_Register("PrefabMerge", &Suite_PrefabMerge::RunSuite);
