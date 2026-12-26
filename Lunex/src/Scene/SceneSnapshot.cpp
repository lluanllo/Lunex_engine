#include "stpch.h"
#include "SceneSnapshot.h"

#include "Scene.h"
#include "Entity.h"
#include "Components.h"
#include "SceneSerializer.h"

#include <yaml-cpp/yaml.h>

#include <chrono>
#include <sstream>

namespace Lunex {

	// ============================================================================
	// CAPTURE
	// ============================================================================

	Ref<const SceneSnapshot::EntityState> SceneSnapshot::ParseEntity(const std::string& text, uint64_t& outID) {
		auto state = CreateRef<EntityState>();
		state->Text = text;
		try {
			const YAML::Node node = YAML::Load(text);
			outID = node["Entity"].as<uint64_t>(0);
			for (auto it = node.begin(); it != node.end(); ++it) {
				const std::string key = it->first.as<std::string>();
				if (key == "Entity") continue;
				state->Components[key] = YAML::Dump(it->second);
			}
			if (node["TagComponent"]) state->Tag = node["TagComponent"]["Tag"].as<std::string>("");
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Scene snapshot: {0}", e.what()); outID = 0; }
		return state;
	}

	namespace {
		// What goes with a bone is put in its place by the engine, frame after frame: when only its position or its turn differ,
		// nobody edited it. (A hand that moves it changes the offset of its attachment, and that does count.)
		bool OnlyFollowsItsBone(Entity entity, const SceneSnapshot::EntityState& before, const SceneSnapshot::EntityState& now) {
			if (!entity.HasComponent<BoneAttachmentComponent>() || !entity.GetComponent<BoneAttachmentComponent>().Placed) return false;
			if (before.Components.size() != now.Components.size()) return false;
			for (const auto& [name, text] : now.Components) {
				const auto old = before.Components.find(name);
				if (old == before.Components.end()) return false;
				if (old->second == text) continue;
				if (name != "TransformComponent") return false;
				const size_t a = text.find("Scale:"), b = old->second.find("Scale:");
				if (a == std::string::npos || b == std::string::npos || text.compare(a, std::string::npos, old->second, b, std::string::npos) != 0) return false;
			}
			return true;
		}
	}

	bool SceneSnapshot::CaptureStep(Scene& scene, const SceneSnapshot* previous, Progress& progress, double budgetMs) {
		const auto start = std::chrono::steady_clock::now();
		if (!progress.Result) {
			progress.Result = CreateRef<SceneSnapshot>();
			progress.Next = 0;
			progress.Pending.clear();
			for (auto e : scene.GetAllEntitiesWith<IDComponent>()) progress.Pending.push_back(static_cast<uint64_t>(Entity{ e, &scene }.GetUUID()));
		}
		std::unordered_map<uint64_t, entt::entity> lookup;
		for (auto e : scene.GetAllEntitiesWith<IDComponent>()) lookup[static_cast<uint64_t>(Entity{ e, &scene }.GetUUID())] = e;
		for (; progress.Next < progress.Pending.size(); progress.Next++) {
			if (budgetMs > 0.0 && (progress.Next & 15) == 15 &&
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() > budgetMs) return false;
			const uint64_t id = progress.Pending[progress.Next];
			auto it = lookup.find(id);
			if (it == lookup.end()) continue;   // removed meanwhile
			std::string text = SceneSerializer::EntityToText(Entity{ it->second, &scene });
			progress.Result->Order.push_back(id);
			const auto old = previous ? previous->Entities.find(id) : progress.Result->Entities.end();
			const bool known = previous && old != previous->Entities.end();
			if (known && old->second->Text == text) { progress.Result->Entities[id] = old->second; continue; }
			uint64_t parsed = 0;
			Ref<const EntityState> state = ParseEntity(text, parsed);
			if (known && OnlyFollowsItsBone(Entity{ it->second, &scene }, *old->second, *state)) state = old->second;
			progress.Result->Entities[id] = std::move(state);
		}
		return true;
	}

	Ref<SceneSnapshot> SceneSnapshot::Capture(Scene& scene, const SceneSnapshot* previous) {
		Progress progress;
		CaptureStep(scene, previous, progress, 0.0);
		return progress.Result;
	}

	bool SceneSnapshot::SameAs(const SceneSnapshot& other) const {
		if (Entities.size() != other.Entities.size()) return false;
		for (const auto& [id, state] : Entities) {
			auto it = other.Entities.find(id);
			if (it == other.Entities.end() || (it->second != state && it->second->Text != state->Text)) return false;
		}
		return true;
	}

	std::string SceneSnapshot::DescribeChange(const SceneSnapshot& from) const {
		std::vector<std::string> added, removed, changed;
		std::string component;
		bool oneComponent = true;
		for (const auto& [id, state] : Entities) {
			auto it = from.Entities.find(id);
			if (it == from.Entities.end()) { added.push_back(state->Tag); continue; }
			if (it->second == state || it->second->Text == state->Text) continue;
			changed.push_back(state->Tag);
			auto note = [&](const std::string& name) { if (component.empty()) component = name; else if (component != name) oneComponent = false; };
			for (const auto& [name, text] : state->Components) {
				auto old = it->second->Components.find(name);
				if (old == it->second->Components.end() || old->second != text) note(name);
			}
			for (const auto& [name, text] : it->second->Components) if (!state->Components.count(name)) note(name);
		}
		for (const auto& [id, state] : from.Entities) if (!Entities.count(id)) removed.push_back(state->Tag);
		auto list = [](const std::vector<std::string>& names) { return names.size() == 1 ? names[0] : std::to_string(names.size()) + " entities"; };
		if (!removed.empty()) return "Delete " + list(removed);
		if (!added.empty()) return "Create " + list(added);
		if (changed.empty()) return "Edit scene";
		std::string what = "Edit";
		if (oneComponent && !component.empty()) {
			what = component;
			if (const size_t at = what.rfind("Component"); at != std::string::npos) what = what.substr(0, at);
			what = what == "Transform" ? "Move" : what == "Tag" ? "Rename" : "Edit " + what + " of";
		}
		return what + " " + list(changed);
	}

	// ============================================================================
	// APPLY
	// ============================================================================

	namespace {
		template<typename T>
		std::string ComponentName() {
			std::string name(entt::type_name<T>().value());
			// "struct Lunex::MeshComponent" / "Lunex::MeshComponent"
			if (const size_t at = name.rfind(':'); at != std::string::npos) name = name.substr(at + 1);
			if (const size_t at = name.rfind(' '); at != std::string::npos) name = name.substr(at + 1);
			return name;
		}

		// Copies the named components from one entity to another / removes them
		template<typename... C>
		void CopyNamed(ComponentGroup<C...>, Entity dst, Entity src, const std::map<std::string, bool>& names) {
			([&] {
				if (!names.count(ComponentName<C>()) || !src.HasComponent<C>()) return;
				// Removed first when it owns runtime objects (bodies, joints): their destroy callbacks must run
				if constexpr (std::is_same_v<C, Rigidbody3DComponent> || std::is_same_v<C, JointComponent>)
					if (dst.HasComponent<C>()) dst.RemoveComponent<C>();
				// The Animator's current frame and editor playback are not saved: undo keeps them
				if constexpr (std::is_same_v<C, AnimatorComponent>) {
					if (dst.HasComponent<C>()) {
						const auto& was = dst.GetComponent<C>();
						const float time = was.Time;
						const bool playing = was.EditorPlaying;
						auto& now = dst.AddOrReplaceComponent<C>(src.GetComponent<C>());
						now.Time = time;
						now.EditorPlaying = playing;
						return;
					}
				}
				// The painted vertex group is editor state too
				if constexpr (std::is_same_v<C, SkinWeightsComponent>) {
					if (dst.HasComponent<C>()) {
						const int active = dst.GetComponent<C>().ActiveGroup;
						auto& now = dst.AddOrReplaceComponent<C>(src.GetComponent<C>());
						now.ActiveGroup = std::clamp(active, 0, std::max(0, static_cast<int>(now.Weights.Groups.size()) - 1));
						return;
					}
				}
				dst.AddOrReplaceComponent<C>(src.GetComponent<C>());
			}(), ...);
		}
		template<typename... C>
		void RemoveNamed(ComponentGroup<C...>, Entity dst, const std::map<std::string, bool>& names) {
			([&] { if (names.count(ComponentName<C>()) && dst.HasComponent<C>()) dst.RemoveComponent<C>(); }(), ...);
		}

		std::string Indent(const std::string& text, const std::string& pad) {
			std::string out = pad;
			for (char c : text) { out += c; if (c == '\n') out += pad; }
			return out;
		}
	}

	void SceneSnapshot::Apply(Scene& scene) const {
		Ref<SceneSnapshot> now = Capture(scene, this);
		Apply(scene, *now);
	}

	void SceneSnapshot::Apply(Scene& scene, const SceneSnapshot& from) const {
		std::unordered_map<uint64_t, entt::entity> lookup;
		for (auto e : scene.GetAllEntitiesWith<IDComponent>()) lookup[static_cast<uint64_t>(Entity{ e, &scene }.GetUUID())] = e;

		// 1. Entities that do not exist in this state
		for (const auto& [id, state] : from.Entities) {
			if (Entities.count(id)) continue;
			auto it = lookup.find(id);
			if (it != lookup.end()) { scene.DestroyEntity(Entity{ it->second, &scene }); lookup.erase(it); }
		}

		// 2. New entities and changed components, loaded into a scratch scene first
		std::ostringstream doc;
		doc << "Entities:\n";
		struct Change { uint64_t ID; bool Create; std::map<std::string, bool> Set, Remove; std::string Tag; };
		std::vector<Change> changes;
		for (uint64_t id : Order) {
			auto it = Entities.find(id);
			if (it == Entities.end()) continue;
			const EntityState& state = *it->second;
			auto old = from.Entities.find(id);
			const bool exists = old != from.Entities.end() && lookup.count(id);
			if (exists && (old->second == it->second || old->second->Text == state.Text)) continue;
			Change change{ id, !exists };
			change.Tag = state.Tag;
			doc << "  - Entity: " << id << "\n";
			for (const auto& [name, text] : state.Components) {
				if (exists) {
					auto prev = old->second->Components.find(name);
					if (prev != old->second->Components.end() && prev->second == text) continue;
				}
				change.Set[name] = true;
				doc << "    " << name << ":\n" << Indent(text, "      ") << "\n";
			}
			if (exists)
				for (const auto& [name, text] : old->second->Components) if (!state.Components.count(name)) change.Remove[name] = true;
			changes.push_back(std::move(change));
		}
		if (changes.empty()) return;

		Ref<Scene> scratch = CreateRef<Scene>();
		if (!SceneSerializer::DeserializeEntities(scratch, doc.str())) return;
		std::unordered_map<uint64_t, entt::entity> loaded;
		for (auto e : scratch->GetAllEntitiesWith<IDComponent>()) loaded[static_cast<uint64_t>(Entity{ e, scratch.get() }.GetUUID())] = e;
		for (const Change& c : changes) {
			auto src = loaded.find(c.ID);
			if (src == loaded.end()) continue;
			Entity source{ src->second, scratch.get() };
			Entity target;
			if (c.Create) target = scene.CreateEntityWithUUID(UUID(c.ID), c.Tag);
			else target = Entity{ lookup[c.ID], &scene };
			if (!c.Tag.empty()) target.GetComponent<TagComponent>().Tag = c.Tag;
			RemoveNamed(AllComponents{}, target, c.Remove);
			CopyNamed(AllComponents{}, target, source, c.Set);
		}
	}

	// ============================================================================
	// TEXT
	// ============================================================================

	std::string SceneSnapshot::ToText() const {
		std::ostringstream out;
		out << "Entities:\n";
		for (uint64_t id : Order) {
			auto it = Entities.find(id);
			if (it == Entities.end()) continue;
			std::string text = Indent(it->second->Text, "    ");
			text[2] = '-';   // "    Entity: .." -> "  - Entity: .."
			out << text << "\n";
		}
		return out.str();
	}

	Ref<SceneSnapshot> SceneSnapshot::FromText(const std::string& yaml) {
		auto snapshot = CreateRef<SceneSnapshot>();
		try {
			const YAML::Node data = YAML::Load(yaml);
			for (const auto& node : data["Entities"]) {
				uint64_t id = 0;
				YAML::Emitter out;
				out << node;
				auto state = ParseEntity(out.c_str(), id);
				if (!id) continue;
				snapshot->Order.push_back(id);
				snapshot->Entities[id] = state;
			}
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Scene snapshot: {0}", e.what()); return nullptr; }
		return snapshot;
	}

}
