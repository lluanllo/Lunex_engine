#pragma once

/**
 * @file AssetTemplates.h
 * @brief Text of the files the "Create" menu writes: a new scene, a C++ script, a material
 * and a prefab made from a mesh.
 */

#include <cstdint>
#include <string>

namespace Lunex::AssetTemplates {

	std::string Scene(const std::string& name);
	std::string Script(const std::string& className);
	std::string Material(const std::string& name, uint64_t id);

	struct PrefabFromMesh {
		std::string Name;
		std::string MeshName;
		std::string MeshPath;   // relative to the asset folder, with '/'
		uint64_t MeshID = 0;
		uint64_t PrefabID = 0;
		uint64_t EntityID = 0;
	};
	std::string Prefab(const PrefabFromMesh& prefab);

}
