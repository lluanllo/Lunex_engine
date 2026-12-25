#pragma once

/**
 * @file PrefabLinks.h
 * @brief Copies of prefabs that stay linked to their file (PrefabLinkComponent).
 *
 * A copy takes the file's later changes and keeps what was changed on it. Scene files are
 * synchronised while they are read; the editor records the changes of each copy before it
 * writes a scene and offers Apply, Revert and Unlink. The merge itself is PrefabMerge.
 */

#include "Scene/Entity.h"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace YAML { class Node; }   // (the editor's panels do not need yaml-cpp)

namespace Lunex::PrefabLinks {

	using Paths = std::vector<std::string>;   // as PrefabMerge's

	// The entities of a scene file, before they are created: stale copies are brought up to date
	YAML::Node SyncNodes(const YAML::Node& entities);

	// The entities (ID -> ID inside the prefab) become a linked copy of the file, under `root`
	void Link(Entity root, const std::filesystem::path& file, const std::unordered_map<uint64_t, uint64_t>& prefabIDs);

	Entity RootOf(Entity entity);                     // of the linked copy it belongs to; empty: none
	std::filesystem::path FileOf(Entity root);
	Paths ChangesOf(Entity entity);      // of this entity; does not touch the scene

	// Before a scene is written: copies of files changed on disk follow, then Changed is recorded
	void BeforeSave(Scene& scene);

	// The changes of the copy go to the file, and the other copies of the scene follow
	bool Apply(Entity root);
	bool Apply(Entity entity, const std::string& path);
	void Revert(Entity root);
	void Revert(Entity entity, const std::string& path);
	void Unlink(Entity root);

}
