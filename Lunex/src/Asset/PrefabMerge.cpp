#include "stpch.h"
#include "PrefabMerge.h"

#include "Scene/EntityClipboardData.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_set>

namespace Lunex::PrefabMerge {

	namespace {
		constexpr const char* kLink = "PrefabLinkComponent";
		constexpr const char* kRelationship = "RelationshipComponent";

		bool Contains(const Paths& paths, const std::string& path) {
			return std::find(paths.begin(), paths.end(), path) != paths.end();
		}
		bool ContainsBelow(const Paths& paths, const std::string& path) {
			const std::string prefix = path + "/";
			return std::any_of(paths.begin(), paths.end(), [&](const std::string& p) { return p.compare(0, prefix.size(), prefix) == 0; });
		}

		// (const: looking for a key must not add it)
		YAML::Node Find(const YAML::Node& map, const std::string& key) { return map[key]; }

		std::vector<std::string> Keys(const YAML::Node& a, const YAML::Node& b) {
			std::vector<std::string> keys;
			std::unordered_set<std::string> seen;
			for (const YAML::Node* map : { &a, &b }) {
				if (!map->IsDefined() || !map->IsMap()) continue;
				for (const auto& pair : *map) {
					std::string key = pair.first.as<std::string>();
					if (seen.insert(key).second) keys.push_back(std::move(key));
				}
			}
			return keys;
		}

		bool IsRootPlace(const std::string& component, const std::string& field) {
			return component == "TransformComponent" && (field == "Translation" || field == "Rotation");
		}
		bool Ignored(const std::string& component, bool isRoot) {
			return component == "Entity" || component == kLink || component == kRelationship || (isRoot && component == "TagComponent");
		}

		// ---- Fields ----

		void DiffMap(const YAML::Node& mine, const YAML::Node& prefab, const std::string& component, const std::string& prefix, bool isRoot, Paths& out) {
			for (const std::string& key : Keys(mine, prefab)) {
				if (isRoot && prefix == component && IsRootPlace(component, key)) continue;
				const YAML::Node m = Find(mine, key), p = Find(prefab, key);
				const std::string path = prefix + "/" + key;
				if (m && p && m.IsMap() && p.IsMap()) DiffMap(m, p, component, path, isRoot, out);
				else if (!m || !p || !Equal(m, p)) out.push_back(path);
			}
		}

		YAML::Node MergeMap(const YAML::Node& mine, const YAML::Node& prefab, const std::string& component, const std::string& prefix, const Paths& changed, bool isRoot) {
			YAML::Node result(YAML::NodeType::Map);
			for (const std::string& key : Keys(mine, prefab)) {
				const YAML::Node m = Find(mine, key), p = Find(prefab, key);
				const std::string path = prefix + "/" + key;
				const bool keep = Contains(changed, path) || (isRoot && prefix == component && IsRootPlace(component, key));
				if (keep) { if (m) result[key] = m; }
				// Not in the prefab: it is at its default there, unless something below was changed here
				else if (!p) { if (m && ContainsBelow(changed, path)) result[key] = m; }
				else if (m && m.IsMap() && p.IsMap()) result[key] = MergeMap(m, p, component, path, changed, isRoot);
				else if (m && Equal(m, p)) result[key] = m;
				else result[key] = p;
			}
			return result;
		}

		// ---- Entities of a scene ----

		uint64_t IdOf(const YAML::Node& node) { return Find(node, "Entity").as<uint64_t>(0); }

		uint64_t ParentOf(const YAML::Node& node) {
			const YAML::Node relationship = Find(node, kRelationship);
			return relationship && relationship["ParentID"] ? Find(relationship, "ParentID").as<uint64_t>(0) : 0;
		}

		std::string LinkText(const YAML::Node& node, const char* key) {
			const YAML::Node link = Find(node, kLink);
			return link && link[key] ? Find(link, key).as<std::string>("") : std::string();
		}
		Paths LinkList(const YAML::Node& node, const char* key) {
			Paths out;
			const YAML::Node link = Find(node, kLink);
			if (link && link[key]) for (const auto& item : Find(link, key)) out.push_back(item.as<std::string>(""));
			return out;
		}
		void SetList(YAML::Node& node, const char* key, const Paths& values) {
			YAML::Node list(YAML::NodeType::Sequence);
			for (const std::string& value : values) list.push_back(value);
			node[kLink][key] = list;
		}
		YAML::Node NewLink(const std::string& source) {
			YAML::Node link(YAML::NodeType::Map);
			link["Prefab"] = "";
			link["Source"] = source;
			link["Changed"] = YAML::Node(YAML::NodeType::Sequence);
			link["Version"] = "";
			link["Removed"] = YAML::Node(YAML::NodeType::Sequence);
			return link;
		}

		struct CopyView {
			std::unordered_map<uint64_t, size_t> Index;            // every entity of the scene
			std::unordered_map<uint64_t, uint64_t> Parents;
			std::vector<uint64_t> Members;                         // the root and what is under it, parents first
			std::unordered_map<std::string, uint64_t> Linked;      // source -> entity (the first that has it)
			std::unordered_map<uint64_t, std::string> Sources;     // the reverse
		};

		CopyView Look(const Nodes& scene, uint64_t root) {
			CopyView view;
			std::unordered_map<uint64_t, std::vector<uint64_t>> children;
			for (size_t i = 0; i < scene.size(); i++) {
				const uint64_t id = IdOf(scene[i]);
				view.Index[id] = i;
				view.Parents[id] = ParentOf(scene[i]);
			}
			for (const YAML::Node& node : scene) children[ParentOf(node)].push_back(IdOf(node));
			if (!view.Index.count(root)) return view;
			std::unordered_set<uint64_t> seen{ root };
			view.Members.push_back(root);
			for (size_t i = 0; i < view.Members.size(); i++) {
				const uint64_t id = view.Members[i];
				const std::string source = LinkText(scene[view.Index[id]], "Source");
				if (!source.empty() && view.Linked.emplace(source, id).second) view.Sources[id] = source;
				for (uint64_t child : children[id])
					// (a linked copy inside this one is its own: nesting is not followed)
					if (LinkText(scene[view.Index[child]], "Prefab").empty() && seen.insert(child).second) view.Members.push_back(child);
			}
			return view;
		}

		// An entity of the prefab with the IDs of the copy, so that references between them match
		YAML::Node RemappedNode(const YAML::Node& node, const std::unordered_map<uint64_t, uint64_t>& ids) {
			return YAML::Load(RemapEntityIDs(YAML::Dump(node), IdOf(node), ids));
		}
		std::unordered_map<std::string, YAML::Node> Remapped(const PrefabData& prefab, const std::unordered_map<uint64_t, uint64_t>& ids) {
			std::unordered_map<std::string, YAML::Node> out;
			for (const YAML::Node& node : prefab.Entities) out.emplace(SourceOf(IdOf(node)), RemappedNode(node, ids));
			return out;
		}

		std::unordered_map<uint64_t, uint64_t> IdsInCopy(const PrefabData& prefab, const CopyView& view) {
			std::unordered_map<uint64_t, uint64_t> ids;
			for (const YAML::Node& node : prefab.Entities)
				if (const auto it = view.Linked.find(SourceOf(IdOf(node))); it != view.Linked.end()) ids[IdOf(node)] = it->second;
			return ids;
		}

		// RelationshipComponent of `nodes` from the parent of each
		void WriteHierarchy(Nodes& nodes, const std::vector<size_t>& which, const std::unordered_map<uint64_t, uint64_t>& parents) {
			std::unordered_map<uint64_t, std::vector<uint64_t>> children;
			for (const YAML::Node& node : nodes) {
				const uint64_t id = IdOf(node);
				if (const auto it = parents.find(id); it != parents.end() && it->second) children[it->second].push_back(id);
			}
			for (size_t index : which) {
				YAML::Node& node = nodes[index];
				const uint64_t id = IdOf(node);
				const auto parentIt = parents.find(id);
				const uint64_t parent = parentIt == parents.end() ? 0 : parentIt->second;
				std::vector<uint64_t> wanted = children[id], ordered;
				const YAML::Node old = Find(node, kRelationship);
				if (old && old["ChildrenIDs"])
					for (const auto& child : Find(old, "ChildrenIDs")) {
						const auto it = std::find(wanted.begin(), wanted.end(), child.as<uint64_t>(0));
						if (it != wanted.end()) { ordered.push_back(*it); wanted.erase(it); }
					}
				ordered.insert(ordered.end(), wanted.begin(), wanted.end());
				if (!parent && ordered.empty()) { node.remove(kRelationship); continue; }
				YAML::Node relationship(YAML::NodeType::Map), list(YAML::NodeType::Sequence);
				for (uint64_t child : ordered) list.push_back(child);
				relationship["ParentID"] = parent;
				relationship["ChildrenIDs"] = list;
				node[kRelationship] = relationship;
			}
		}

		YAML::Node* EntityOf(PrefabData& prefab, uint64_t id) {
			for (YAML::Node& node : prefab.Entities) if (IdOf(node) == id) return &node;
			return nullptr;
		}
	}

	std::string SourceOf(uint64_t prefabID) {
		char text[24];
		std::snprintf(text, sizeof(text), "p%llx", static_cast<unsigned long long>(prefabID));
		return text;
	}

	std::string Hash(const std::string& text) {
		uint64_t hash = 14695981039346656037ull;
		for (const char c : text) { hash ^= static_cast<unsigned char>(c); hash *= 1099511628211ull; }
		char out[20];
		std::snprintf(out, sizeof(out), "%016llx", static_cast<unsigned long long>(hash));
		return out;
	}

	bool Equal(const YAML::Node& a, const YAML::Node& b) {
		if (a.Type() != b.Type()) return false;
		if (a.IsScalar()) {
			const std::string& x = a.Scalar();
			const std::string& y = b.Scalar();
			if (x == y) return true;
			// Integers (IDs among them) only as text: a tolerance would mix different ones
			if (x.find_first_of(".eE") == std::string::npos && y.find_first_of(".eE") == std::string::npos) return false;
			char* endX = nullptr;
			char* endY = nullptr;
			const double vx = std::strtod(x.c_str(), &endX), vy = std::strtod(y.c_str(), &endY);
			if (x.empty() || y.empty() || *endX || *endY) return false;
			return std::abs(vx - vy) <= 1e-5 * std::max(1.0, std::abs(vx));
		}
		if (a.IsSequence()) {
			if (a.size() != b.size()) return false;
			for (size_t i = 0; i < a.size(); i++) if (!Equal(a[i], b[i])) return false;
			return true;
		}
		if (a.IsMap()) {
			if (a.size() != b.size()) return false;
			for (const auto& pair : a) {
				const YAML::Node other = b[pair.first.as<std::string>()];
				if (!other || !Equal(pair.second, other)) return false;
			}
		}
		return true;
	}

	Paths Diff(const YAML::Node& mine, const YAML::Node& prefab, bool isRoot) {
		Paths out;
		for (const std::string& component : Keys(mine, prefab)) {
			if (Ignored(component, isRoot)) continue;
			const YAML::Node m = Find(mine, component), p = Find(prefab, component);
			if (!m || !p) out.push_back(component);
			else if (m.IsMap() && p.IsMap()) DiffMap(m, p, component, component, isRoot, out);
			else if (!Equal(m, p)) out.push_back(component);
		}
		return out;
	}

	YAML::Node Merge(const YAML::Node& mine, const YAML::Node& prefab, const Paths& changed, bool isRoot) {
		YAML::Node result(YAML::NodeType::Map);
		for (const std::string& component : Keys(mine, prefab)) {
			const YAML::Node m = Find(mine, component), p = Find(prefab, component);
			if (Ignored(component, isRoot) || Contains(changed, component)) { if (m) result[component] = m; }
			else if (!p) continue;
			else if (!m) result[component] = p;
			else if (m.IsMap() && p.IsMap()) result[component] = MergeMap(m, p, component, component, changed, isRoot);
			else result[component] = p;
		}
		return result;
	}

	CopyChanges ChangesOf(const Nodes& scene, uint64_t root, const PrefabData& prefab, uint64_t only) {
		CopyChanges changes;
		const CopyView view = Look(scene, root);
		const auto ids = IdsInCopy(prefab, view);
		std::unordered_set<uint64_t> prefabIDs;
		for (const YAML::Node& node : prefab.Entities) prefabIDs.insert(IdOf(node));

		for (const YAML::Node& node : prefab.Entities) {
			const auto linked = view.Linked.find(SourceOf(IdOf(node)));
			if (linked == view.Linked.end() || (only && linked->second != only)) continue;
			const uint64_t id = linked->second;
			const YAML::Node theirs = RemappedNode(node, ids);
			Paths& paths = changes.Entities[id];
			paths = Diff(scene[view.Index.at(id)], theirs, id == root);
			if (id == root) continue;
			// (the parent in the prefab has the copy's ID after the remap)
			uint64_t expected = ParentOf(theirs);
			if (prefabIDs.count(expected)) expected = 0;   // deleted from the copy
			const uint64_t actual = view.Parents.at(id);
			if (expected ? actual != expected : !view.Sources.count(actual)) paths.push_back("Parent");
		}
		for (const YAML::Node& node : prefab.Entities)
			if (IdOf(node) != prefab.Root && !view.Linked.count(SourceOf(IdOf(node)))) changes.Removed.push_back(SourceOf(IdOf(node)));
		return changes;
	}

	void Store(Nodes& scene, uint64_t root, const CopyChanges& changes) {
		for (YAML::Node& node : scene) {
			const uint64_t id = IdOf(node);
			if (const auto it = changes.Entities.find(id); it != changes.Entities.end()) SetList(node, "Changed", it->second);
			if (id == root) SetList(node, "Removed", changes.Removed);
		}
	}

	void SyncCopy(Nodes& scene, uint64_t root, const PrefabData& prefab, const NewID& newID) {
		const CopyView view = Look(scene, root);
		if (view.Members.empty()) return;
		const Paths removed = LinkList(scene[view.Index.at(root)], "Removed");

		std::unordered_map<uint64_t, uint64_t> prefabParents;
		for (const YAML::Node& node : prefab.Entities) prefabParents[IdOf(node)] = ParentOf(node);

		std::unordered_map<uint64_t, uint64_t> ids = IdsInCopy(prefab, view);
		ids[prefab.Root] = root;
		// The prefab's entities the copy lacks: parents first; not under one the user deleted
		std::vector<uint64_t> added;
		for (bool more = true; more;) {
			more = false;
			for (const YAML::Node& node : prefab.Entities) {   // (in the file's order)
				const uint64_t id = IdOf(node);
				if (ids.count(id) || !ids.count(prefabParents[id]) || Contains(removed, SourceOf(id))) continue;
				ids[id] = newID();
				added.push_back(id);
				more = true;
			}
		}
		const auto theirs = Remapped(prefab, ids);
		std::unordered_map<uint64_t, uint64_t> prefabIDs;   // of the copy -> of the prefab
		for (const auto& [from, to] : ids) prefabIDs[to] = from;

		std::unordered_set<uint64_t> gone;
		for (const auto& [source, id] : view.Linked)
			if (id != root && !theirs.count(source)) gone.insert(id);

		auto parents = view.Parents;
		auto wantedParent = [&](uint64_t prefabID) {
			uint64_t above = prefabParents[prefabID];
			for (size_t i = 0; above && !ids.count(above) && i < prefabParents.size(); i++) above = prefabParents[above];
			return ids.count(above) ? ids[above] : root;
		};
		for (const auto& [source, id] : view.Linked) {
			if (id == root || gone.count(id) || !prefabIDs.count(id)) continue;
			if (!Contains(LinkList(scene[view.Index.at(id)], "Changed"), "Parent")) parents[id] = wantedParent(prefabIDs[id]);
		}
		for (uint64_t id : added) parents[ids[id]] = wantedParent(id);
		// What hung from a deleted entity moves to its parent
		for (auto& [id, parent] : parents)
			for (size_t i = 0; parent && gone.count(parent) && i < view.Members.size(); i++) parent = view.Parents.at(parent);
		// A parent the copy chose and one the prefab moved can close a loop: out to the root
		for (uint64_t id : view.Members) {
			std::unordered_set<uint64_t> seen{ id };
			for (uint64_t at = parents[id]; at && id != root; at = parents[at])
				if (!seen.insert(at).second) { parents[id] = root; break; }
		}

		for (const auto& [source, id] : view.Linked) {
			const auto it = theirs.find(source);
			if (it == theirs.end()) continue;
			YAML::Node& mine = scene[view.Index.at(id)];
			mine.reset(Merge(mine, it->second, LinkList(mine, "Changed"), id == root));
		}

		Nodes result;
		for (const YAML::Node& node : scene) if (!gone.count(IdOf(node))) result.push_back(node);
		for (uint64_t id : added) {
			YAML::Node node = YAML::Clone(theirs.at(SourceOf(id)));
			node.remove(kRelationship);
			node[kLink] = NewLink(SourceOf(id));
			result.push_back(node);
		}

		std::unordered_set<uint64_t> touched(view.Members.begin(), view.Members.end());
		for (uint64_t id : added) touched.insert(ids[id]);
		for (const auto& [id, parent] : view.Parents) if (touched.count(parent)) touched.insert(id);   // nested copies under it
		std::vector<size_t> which;
		for (size_t i = 0; i < result.size(); i++) if (touched.count(IdOf(result[i]))) which.push_back(i);
		WriteHierarchy(result, which, parents);
		scene = std::move(result);
	}

	PrefabData ApplyAll(Nodes& scene, uint64_t root, const PrefabData& prefab, const NewID& newID) {
		const CopyView view = Look(scene, root);
		if (view.Members.empty()) return prefab;
		std::unordered_map<std::string, uint64_t> known;
		for (const YAML::Node& node : prefab.Entities) known[SourceOf(IdOf(node))] = IdOf(node);

		std::unordered_map<uint64_t, uint64_t> ids;   // of the copy -> of the prefab
		for (uint64_t id : view.Members) {
			const auto source = view.Sources.find(id);
			const auto it = source == view.Sources.end() ? known.end() : known.find(source->second);
			ids[id] = it == known.end() ? newID() : it->second;
		}
		ids[root] = prefab.Root;

		PrefabData result;
		result.Root = prefab.Root;
		std::unordered_map<uint64_t, uint64_t> parents;
		for (uint64_t id : view.Members) {
			YAML::Node& mine = scene[view.Index.at(id)];
			YAML::Node entity = YAML::Load(RemapEntityIDs(YAML::Dump(mine), id, ids));
			entity["Entity"] = ids[id];
			entity.remove(kLink);
			entity.remove(kRelationship);
			if (id == root) {
				// The name and the place of the prefab stay its own
				for (const YAML::Node& old : prefab.Entities) {
					if (IdOf(old) != prefab.Root) continue;
					if (const YAML::Node tag = Find(old, "TagComponent")) entity["TagComponent"] = YAML::Clone(tag);
					const YAML::Node transform = Find(old, "TransformComponent");
					for (const char* field : { "Translation", "Rotation" })
						if (transform && transform[field]) entity["TransformComponent"][field] = YAML::Clone(transform[field]);
				}
			}
			else parents[ids[id]] = ids[view.Parents.at(id)];
			result.Entities.push_back(entity);

			// Added by the user (or a second one of the same source): linked from now on
			const std::string source = SourceOf(ids[id]);
			if (LinkText(mine, "Source") != source) {
				if (!mine[kLink]) mine[kLink] = NewLink(source);
				else mine[kLink]["Source"] = source;
			}
		}
		std::vector<size_t> all(result.Entities.size());
		for (size_t i = 0; i < all.size(); i++) all[i] = i;
		WriteHierarchy(result.Entities, all, parents);
		return result;
	}

	bool ApplyOne(const Nodes& scene, uint64_t root, PrefabData& prefab, uint64_t entity, const std::string& path) {
		const CopyView view = Look(scene, root);
		const auto source = view.Sources.find(entity);
		if (source == view.Sources.end()) return false;
		std::unordered_map<uint64_t, uint64_t> ids;   // of the copy -> of the prefab
		for (const auto& [prefabID, id] : IdsInCopy(prefab, view)) ids[id] = prefabID;
		const auto own = ids.find(entity);
		if (own == ids.end()) return false;
		YAML::Node* target = EntityOf(prefab, own->second);
		if (!target) return false;

		if (path == "Parent") {
			const auto above = ids.find(view.Parents.at(entity));
			if (above == ids.end()) return false;   // under an entity the prefab does not have
			std::unordered_map<uint64_t, uint64_t> parents;
			for (const YAML::Node& node : prefab.Entities) parents[IdOf(node)] = ParentOf(node);
			for (uint64_t at = above->second; at; at = parents[at]) if (at == own->second) return false;
			parents[own->second] = above->second;
			std::vector<size_t> all(prefab.Entities.size());
			for (size_t i = 0; i < all.size(); i++) all[i] = i;
			WriteHierarchy(prefab.Entities, all, parents);
			return true;
		}

		YAML::Node from = YAML::Load(RemapEntityIDs(YAML::Dump(scene[view.Index.at(entity)]), entity, ids));
		YAML::Node to = *target;
		size_t start = 0;
		for (;;) {
			const size_t slash = path.find('/', start);
			const std::string key = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
			const YAML::Node value = Find(from, key);
			if (slash == std::string::npos) {
				if (value) to[key] = YAML::Clone(value);
				else to.remove(key);
				return true;
			}
			if (!value) return false;
			if (!to[key]) to[key] = YAML::Node(YAML::NodeType::Map);
			from.reset(value);
			to.reset(to[key]);
			start = slash + 1;
		}
	}

}
