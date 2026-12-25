#include "stpch.h"
#include "PrefabLinks.h"

#include "Prefab.h"
#include "PrefabMerge.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/SceneSerializer.h"
#include "Scene/SceneSnapshot.h"

#include <fstream>
#include <sstream>
#include <unordered_set>

namespace Lunex::PrefabLinks {

	using PrefabMerge::Nodes;
	using PrefabMerge::PrefabData;

	namespace {
		// One state the file has had since it was first read here: a copy is compared with the
		// one it was synchronised with, not with the latest
		struct Version {
			PrefabData Raw, Normal;   // as read; as today's serializer writes it (made when needed)
		};
		struct File {
			std::filesystem::file_time_type Time{};
			std::string Current;      // hash; empty: cannot be linked
			std::unordered_map<std::string, Version> Versions;
		};

		std::unordered_map<std::string, File> s_Files;

		uint64_t NewUUID() { return static_cast<uint64_t>(UUID()); }

		void WarnOnce(const std::string& path, const char* why) {
			static std::unordered_set<std::string> warned;
			if (warned.insert(path).second) LNX_LOG_WARN("Prefab {0} {1}: its copies stay as they are", path, why);
		}

		bool ReadRaw(const std::filesystem::path& path, PrefabData& data) {
			const Ref<Prefab> prefab = Prefab::LoadFromFile(path);
			if (!prefab || !prefab->CanBeLinked()) return false;
			data.Root = static_cast<uint64_t>(prefab->GetRootEntityID());
			for (const PrefabEntityData& entity : prefab->GetEntityData()) {
				YAML::Node node = YAML::Load(entity.Components[0].SerializedData);
				node["Entity"] = static_cast<uint64_t>(entity.EntityID);
				// The file's own lists are the hierarchy (the text has the one of the scene it came from)
				node.remove("RelationshipComponent");
				node.remove("PrefabLinkComponent");
				if (entity.LocalParentID != 0 || !entity.LocalChildIDs.empty()) {
					YAML::Node relationship, children(YAML::NodeType::Sequence);
					for (UUID child : entity.LocalChildIDs) children.push_back(static_cast<uint64_t>(child));
					relationship["ParentID"] = static_cast<uint64_t>(entity.LocalParentID);
					relationship["ChildrenIDs"] = children;
					node["RelationshipComponent"] = relationship;
				}
				data.Entities.push_back(node);
			}
			return true;
		}

		// The file of a stored path, read again when it changed. Null: missing or too old
		File* Open(const std::string& stored) {
			const std::filesystem::path path = Project::ResolveAssetPath(stored);
			std::error_code error;
			const auto time = std::filesystem::last_write_time(path, error);
			if (error) { WarnOnce(stored, "was not found"); return nullptr; }
			File& file = s_Files[path.string()];
			if (time != file.Time) {
				file.Time = time;
				file.Current.clear();
				std::ifstream in(path, std::ios::binary);
				std::stringstream text;
				text << in.rdbuf();
				const std::string hash = PrefabMerge::Hash(text.str());
				try {
					if (file.Versions.count(hash)) file.Current = hash;
					else if (PrefabData raw; ReadRaw(path, raw)) { file.Versions[hash].Raw = std::move(raw); file.Current = hash; }
				}
				catch (const YAML::Exception& e) { LNX_LOG_ERROR("Prefab {0}: {1}", stored, e.what()); }
			}
			if (file.Current.empty()) { WarnOnce(stored, "cannot be linked to (save it again)"); return nullptr; }
			return &file;
		}

		const PrefabData& Normal(Version& version) {
			if (!version.Normal.Entities.empty()) return version.Normal;
			YAML::Node list(YAML::NodeType::Sequence), document;
			for (const YAML::Node& node : version.Raw.Entities) list.push_back(node);
			document["Entities"] = list;
			Ref<Scene> scratch = CreateRef<Scene>();
			SceneSerializer::DeserializeEntities(scratch, YAML::Dump(document));
			version.Normal.Root = version.Raw.Root;
			for (const YAML::Node& node : version.Raw.Entities) {
				Entity entity = scratch->GetEntityByUUID(UUID(node["Entity"].as<uint64_t>()));
				version.Normal.Entities.push_back(entity ? YAML::Load(SceneSerializer::EntityToText(entity)) : node);
			}
			return version.Normal;
		}

		std::string RootPrefab(const YAML::Node& node) {
			const YAML::Node link = node["PrefabLinkComponent"];
			return link && link["Prefab"] ? link["Prefab"].as<std::string>("") : std::string();
		}
		YAML::Node Find(const Nodes& scene, uint64_t id) {
			for (const YAML::Node& node : scene) if (node["Entity"].as<uint64_t>(0) == id) return node;
			return {};
		}

		// Brings the copy of `root` in `nodes` to the file's current state. False: it already was
		bool Follow(Nodes& nodes, uint64_t root, File& file, bool recordChanges) {
			YAML::Node node = Find(nodes, root);
			const std::string synced = node["PrefabLinkComponent"]["Version"].as<std::string>("");
			if (synced == file.Current) return false;
			// What the copy changed, seen against what it was synchronised with
			if (const auto old = file.Versions.find(synced); recordChanges && old != file.Versions.end())
				PrefabMerge::Store(nodes, root, PrefabMerge::ChangesOf(nodes, root, Normal(old->second)));
			PrefabMerge::SyncCopy(nodes, root, Normal(file.Versions[file.Current]), NewUUID);
			Find(nodes, root)["PrefabLinkComponent"]["Version"] = file.Current;
			return true;
		}

		// ---- The open scene ----

		struct SceneNodes {
			Ref<SceneSnapshot> Before;
			Nodes Entities;
		};

		SceneNodes Read(Scene& scene) {
			SceneNodes out{ SceneSnapshot::Capture(scene) };
			for (uint64_t id : out.Before->Order) out.Entities.push_back(YAML::Load(out.Before->Entities.at(id)->Text));
			return out;
		}

		// Only what differs is touched: the rest keeps its runtime state
		void Write(Scene& scene, const SceneNodes& nodes) {
			SceneSnapshot after;
			for (const YAML::Node& node : nodes.Entities) {
				const uint64_t id = node["Entity"].as<uint64_t>();
				after.Order.push_back(id);
				const auto old = nodes.Before->Entities.find(id);
				if (old != nodes.Before->Entities.end() && PrefabMerge::Equal(YAML::Load(old->second->Text), node)) { after.Entities[id] = old->second; continue; }
				uint64_t parsed = 0;
				after.Entities[id] = SceneSnapshot::ParseEntity(YAML::Dump(node), parsed);
			}
			after.Apply(scene, *nodes.Before);
		}

		std::vector<Entity> RootsIn(Scene& scene) {
			std::vector<Entity> roots;
			for (auto id : scene.GetAllEntitiesWith<PrefabLinkComponent>()) {
				Entity entity{ id, &scene };
				if (!entity.GetComponent<PrefabLinkComponent>().Prefab.empty()) roots.push_back(entity);
			}
			return roots;
		}

		// What PrefabMerge needs of the entities that are not compared
		YAML::Node Outline(Scene& scene, Entity entity) {
			YAML::Node node;
			node["Entity"] = static_cast<uint64_t>(entity.GetUUID());
			if (entity.HasComponent<PrefabLinkComponent>()) {
				const auto& link = entity.GetComponent<PrefabLinkComponent>();
				node["PrefabLinkComponent"]["Prefab"] = link.Prefab;
				node["PrefabLinkComponent"]["Source"] = link.Source;
			}
			if (Entity parent = scene.GetParent(entity)) node["RelationshipComponent"]["ParentID"] = static_cast<uint64_t>(parent.GetUUID());
			return node;
		}

		// The entities of the copy as text: enough to compare it, without reading the whole scene.
		// With `only`, that one, and the outline of the others
		Nodes CopyNodes(Entity root, Entity only) {
			Scene& scene = *root.GetScene();
			Nodes nodes;
			std::vector<Entity> open{ root };
			std::unordered_set<uint64_t> seen;
			for (size_t i = 0; i < open.size(); i++) {
				Entity entity = open[i];
				if (!seen.insert(static_cast<uint64_t>(entity.GetUUID())).second) continue;
				nodes.push_back(!only || entity == only ? YAML::Load(SceneSerializer::EntityToText(entity)) : Outline(scene, entity));
				for (Entity child : scene.GetChildren(entity)) open.push_back(child);
			}
			return nodes;
		}

		// The changes of the copy (or of `only`, one of its entities) against the version it is synchronised with
		bool Compare(Entity root, PrefabMerge::CopyChanges& changes, Entity only = {}) {
			const auto& link = root.GetComponent<PrefabLinkComponent>();
			File* file = Open(link.Prefab);
			if (!file) return false;
			const auto version = file->Versions.find(link.Version);
			if (version == file->Versions.end()) return false;
			const Nodes nodes = CopyNodes(root, only);
			changes = PrefabMerge::ChangesOf(nodes, static_cast<uint64_t>(root.GetUUID()), Normal(version->second), only ? static_cast<uint64_t>(only.GetUUID()) : 0);
			return true;
		}

		bool WriteFile(const std::filesystem::path& path, const PrefabData& data) {
			Ref<Prefab> prefab = Prefab::LoadFromFile(path);
			if (!prefab) return false;
			std::vector<PrefabEntityData> entities;
			for (const YAML::Node& node : data.Entities) {
				PrefabEntityData entity;
				entity.EntityID = UUID(node["Entity"].as<uint64_t>());
				if (node["TagComponent"]) entity.Tag = node["TagComponent"]["Tag"].as<std::string>("");
				entity.LocalParentID = UUID(0);
				if (const YAML::Node relationship = node["RelationshipComponent"]) {
					entity.LocalParentID = UUID(relationship["ParentID"].as<uint64_t>(0));
					for (const auto& child : relationship["ChildrenIDs"]) entity.LocalChildIDs.push_back(UUID(child.as<uint64_t>()));
				}
				entity.Components.push_back({ "EntityData", YAML::Dump(node) });
				entities.push_back(std::move(entity));
			}
			prefab->SetEntityData(std::move(entities));
			if (!prefab->SaveToFile(path)) return false;
			s_Files[path.string()].Time = {};   // (two writes can share a file time)
			return true;
		}

		// Apply: `change` makes the new file from the scene's copy and tells what the copy keeps
		bool ApplyWith(Entity root, const std::function<bool(Nodes&, PrefabData&)>& change) {
			Scene& scene = *root.GetScene();
			const uint64_t rootID = static_cast<uint64_t>(root.GetUUID());
			const std::string stored = root.GetComponent<PrefabLinkComponent>().Prefab;
			File* file = Open(stored);
			if (!file) return false;

			SceneNodes nodes = Read(scene);
			Follow(nodes.Entities, rootID, *file, true);
			PrefabData data = Normal(file->Versions[file->Current]);
			for (YAML::Node& node : data.Entities) node.reset(YAML::Clone(node));

			// Every copy of the file records its changes while the old version is at hand
			std::vector<uint64_t> roots;
			for (Entity other : RootsIn(scene)) if (other.GetComponent<PrefabLinkComponent>().Prefab == stored) roots.push_back(static_cast<uint64_t>(other.GetUUID()));
			for (uint64_t id : roots) {
				const std::string synced = Find(nodes.Entities, id)["PrefabLinkComponent"]["Version"].as<std::string>("");
				if (const auto old = file->Versions.find(synced); old != file->Versions.end())
					PrefabMerge::Store(nodes.Entities, id, PrefabMerge::ChangesOf(nodes.Entities, id, Normal(old->second)));
			}
			if (!change(nodes.Entities, data)) return false;
			const std::filesystem::path path = Project::ResolveAssetPath(stored);
			if (!WriteFile(path, data)) return false;
			file = Open(stored);
			if (!file) return false;
			for (uint64_t id : roots) {
				PrefabMerge::SyncCopy(nodes.Entities, id, Normal(file->Versions[file->Current]), NewUUID);
				// (what is now the same as the file stops being a change)
				PrefabMerge::Store(nodes.Entities, id, PrefabMerge::ChangesOf(nodes.Entities, id, Normal(file->Versions[file->Current])));
				Find(nodes.Entities, id)["PrefabLinkComponent"]["Version"] = file->Current;
			}
			Write(scene, nodes);
			return true;
		}
	}

	YAML::Node SyncNodes(const YAML::Node& entities) {
		bool stale = false;
		for (const auto& node : entities) {
			const std::string prefab = RootPrefab(node);
			if (prefab.empty()) continue;
			const File* file = Open(prefab);
			if (file && node["PrefabLinkComponent"]["Version"].as<std::string>("") != file->Current) stale = true;
		}
		if (!stale) return entities;

		Nodes nodes;
		for (const auto& node : entities) nodes.push_back(node);
		std::vector<std::pair<uint64_t, std::string>> roots;
		for (const YAML::Node& node : nodes)
			if (const std::string prefab = RootPrefab(node); !prefab.empty()) roots.push_back({ node["Entity"].as<uint64_t>(0), prefab });
		for (const auto& [id, prefab] : roots)
			// (the Changed stored in the file were recorded when it was saved)
			if (File* file = Open(prefab); file && Follow(nodes, id, *file, false))
				LNX_LOG_INFO("Prefab {0} changed: a copy of it takes the changes", prefab);
		YAML::Node result(YAML::NodeType::Sequence);
		for (const YAML::Node& node : nodes) result.push_back(node);
		return result;
	}

	void Link(Entity root, const std::filesystem::path& path, const std::unordered_map<uint64_t, uint64_t>& prefabIDs) {
		const std::string stored = Project::StoredAssetPath(path);
		const File* file = Open(stored);
		if (!root || !file) return;
		Scene& scene = *root.GetScene();
		for (const auto& [id, prefabID] : prefabIDs) {
			Entity entity = scene.GetEntityByUUID(UUID(id));
			if (!entity) continue;
			PrefabLinkComponent link;
			link.Source = PrefabMerge::SourceOf(prefabID);
			if (entity == root) { link.Prefab = stored; link.Version = file->Current; }
			entity.AddOrReplaceComponent<PrefabLinkComponent>(link);
		}
	}

	Entity RootOf(Entity entity) {
		if (!entity || !entity.HasComponent<PrefabLinkComponent>()) return {};
		Scene& scene = *entity.GetScene();
		for (Entity at = entity; at; at = scene.GetParent(at))
			if (at.HasComponent<PrefabLinkComponent>() && !at.GetComponent<PrefabLinkComponent>().Prefab.empty()) return at;
		return {};
	}

	std::filesystem::path FileOf(Entity root) {
		return Project::ResolveAssetPath(root.GetComponent<PrefabLinkComponent>().Prefab);
	}

	Paths ChangesOf(Entity entity) {
		Entity root = RootOf(entity);
		PrefabMerge::CopyChanges changes;
		if (!root || !Compare(root, changes, entity)) return {};
		return changes.Entities[static_cast<uint64_t>(entity.GetUUID())];
	}

	void BeforeSave(Scene& scene) {
		std::vector<Entity> roots = RootsIn(scene);
		if (roots.empty()) return;

		// Files changed on disk while the scene was open
		std::vector<std::pair<uint64_t, std::string>> stale;
		for (Entity root : roots) {
			const auto& link = root.GetComponent<PrefabLinkComponent>();
			if (const File* file = Open(link.Prefab); file && file->Current != link.Version)
				stale.push_back({ static_cast<uint64_t>(root.GetUUID()), link.Prefab });
		}
		if (!stale.empty()) {
			SceneNodes nodes = Read(scene);
			for (const auto& [id, prefab] : stale)
				if (File* file = Open(prefab)) Follow(nodes.Entities, id, *file, true);
			Write(scene, nodes);
			roots = RootsIn(scene);
		}

		for (Entity root : roots) {
			PrefabMerge::CopyChanges changes;
			if (!Compare(root, changes)) continue;
			for (const auto& [id, paths] : changes.Entities)
				if (Entity entity = scene.GetEntityByUUID(UUID(id))) entity.GetComponent<PrefabLinkComponent>().Changed = paths;
			root.GetComponent<PrefabLinkComponent>().Removed = changes.Removed;
		}
	}

	bool Apply(Entity root) {
		const uint64_t id = static_cast<uint64_t>(root.GetUUID());
		return ApplyWith(root, [id](Nodes& scene, PrefabData& data) {
			data = PrefabMerge::ApplyAll(scene, id, data, NewUUID);
			// The file has everything this copy has: nothing of it is a change or missing any more
			YAML::Node link = Find(scene, id)["PrefabLinkComponent"];
			link["Removed"] = YAML::Node(YAML::NodeType::Sequence);
			link["Changed"] = YAML::Node(YAML::NodeType::Sequence);
			return true;
		});
	}

	bool Apply(Entity entity, const std::string& path) {
		Entity root = RootOf(entity);
		if (!root) return false;
		const uint64_t rootID = static_cast<uint64_t>(root.GetUUID()), id = static_cast<uint64_t>(entity.GetUUID());
		return ApplyWith(root, [rootID, id, path](Nodes& scene, PrefabData& data) {
			if (!PrefabMerge::ApplyOne(scene, rootID, data, id, path)) {
				LNX_LOG_WARN("Prefab: '{0}' cannot be applied on its own", path);
				return false;
			}
			// No longer a change: the copy takes it from the file
			YAML::Node link = Find(scene, id)["PrefabLinkComponent"];
			YAML::Node kept(YAML::NodeType::Sequence);
			for (const auto& item : link["Changed"]) if (item.as<std::string>() != path) kept.push_back(item);
			link["Changed"] = kept;
			return true;
		});
	}

	static void RevertIn(Entity root, const std::function<void(PrefabMerge::CopyChanges&)>& forget) {
		Scene& scene = *root.GetScene();
		const uint64_t rootID = static_cast<uint64_t>(root.GetUUID());
		File* file = Open(root.GetComponent<PrefabLinkComponent>().Prefab);
		if (!file) return;
		SceneNodes nodes = Read(scene);
		Follow(nodes.Entities, rootID, *file, true);
		const PrefabData& data = Normal(file->Versions[file->Current]);
		PrefabMerge::CopyChanges changes = PrefabMerge::ChangesOf(nodes.Entities, rootID, data);
		forget(changes);
		PrefabMerge::Store(nodes.Entities, rootID, changes);
		PrefabMerge::SyncCopy(nodes.Entities, rootID, data, NewUUID);
		Write(scene, nodes);
	}

	void Revert(Entity root) {
		RevertIn(root, [](PrefabMerge::CopyChanges& changes) {
			for (auto& [id, paths] : changes.Entities) paths.clear();
			changes.Removed.clear();
		});
	}

	void Revert(Entity entity, const std::string& path) {
		Entity root = RootOf(entity);
		if (!root) return;
		const uint64_t id = static_cast<uint64_t>(entity.GetUUID());
		RevertIn(root, [id, path](PrefabMerge::CopyChanges& changes) {
			auto& paths = changes.Entities[id];
			paths.erase(std::remove(paths.begin(), paths.end(), path), paths.end());
		});
	}

	void Unlink(Entity root) {
		if (!root) return;
		Scene& scene = *root.GetScene();
		std::vector<Entity> open{ root };
		for (size_t i = 0; i < open.size(); i++) {
			Entity entity = open[i];
			for (Entity child : scene.GetChildren(entity))
				// (a linked copy inside this one keeps its own link)
				if (!child.HasComponent<PrefabLinkComponent>() || child.GetComponent<PrefabLinkComponent>().Prefab.empty()) open.push_back(child);
		}
		for (Entity entity : open)
			if (entity.HasComponent<PrefabLinkComponent>()) entity.RemoveComponent<PrefabLinkComponent>();
	}

}
