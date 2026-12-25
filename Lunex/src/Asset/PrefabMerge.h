#pragma once

/**
 * @file PrefabMerge.h
 * @brief What a copy of a prefab changed, and the copy brought up to a newer prefab.
 *
 * Pure logic over entity YAML as SceneSerializer::EntityToText writes it (no Scene, so
 * Lunex-Tests can test it). A copy is the entities under its root; each carries the ID its
 * entity has inside the prefab (PrefabLinkComponent::Source). The prefab given here must be in
 * the form of today's serializer (PrefabLinks reads and writes it again): a value missing from
 * it is a default, not an unknown one.
 */

#include <yaml-cpp/yaml.h>

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex::PrefabMerge {

	using Paths = std::vector<std::string>;   // "Component/Field/SubField", "Component" or "Parent"
	using Nodes = std::vector<YAML::Node>;    // one per entity
	using NewID = std::function<uint64_t()>;

	// Entities with the IDs and the hierarchy the file has
	struct PrefabData {
		uint64_t Root = 0;
		Nodes Entities;
	};

	struct CopyChanges {
		std::unordered_map<uint64_t, Paths> Entities;   // by entity ID, every linked one
		Paths Removed;                                  // sources deleted from the copy
	};

	std::string SourceOf(uint64_t prefabID);      // "p1a2b": text, so that no ID remapping touches it
	std::string Hash(const std::string& text);    // FNV-1a 64 in hex
	bool Equal(const YAML::Node& a, const YAML::Node& b);   // floats with a small tolerance

	Paths Diff(const YAML::Node& mine, const YAML::Node& prefab, bool isRoot);
	YAML::Node Merge(const YAML::Node& mine, const YAML::Node& prefab, const Paths& changed, bool isRoot);

	// `scene` may hold more than the copy whose root has the ID `root`. With `only`, the fields of that entity
	// alone are compared: of the others it is enough to have Entity, PrefabLinkComponent and RelationshipComponent
	CopyChanges ChangesOf(const Nodes& scene, uint64_t root, const PrefabData& prefab, uint64_t only = 0);
	// Writes them into the PrefabLinkComponent of the entities
	void Store(Nodes& scene, uint64_t root, const CopyChanges& changes);
	// Brings the copy to `prefab`, keeping what its stored Changed and Removed say
	void SyncCopy(Nodes& scene, uint64_t root, const PrefabData& prefab, const NewID& newID);
	// The prefab with everything the copy has. Entities the user added are linked to it
	PrefabData ApplyAll(Nodes& scene, uint64_t root, const PrefabData& prefab, const NewID& newID);
	// The prefab with one change of one entity. False: it cannot be applied alone
	bool ApplyOne(const Nodes& scene, uint64_t root, PrefabData& prefab, uint64_t entity, const std::string& path);

}
