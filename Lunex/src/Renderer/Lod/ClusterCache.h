#pragma once

/**
 * @file ClusterCache.h
 * @brief The clusters of a mesh (MeshClusters, MeshVoxels) kept in files of the project, Cache/Geometry: making them takes
 * long. A file is named after what its mesh holds, so it never has to be thrown away because the mesh changed.
 */

#include "MeshClusters.h"

#include <cstdint>
#include <filesystem>
#include <functional>

namespace Lunex {

	class Mesh;
	struct FoliageSource;

	// Of all that is drawn of it (what an entity writes in its vertices does not count). Never 0
	uint64_t ContentHash(const Mesh& mesh);
	// Empty without a project. Main thread
	std::filesystem::path ClusterFile(uint64_t content);
	// Those of the file if they are there and fit in a mesh of so many vertices, else `build`'s, kept when they took long. Any thread
	MeshClusters LoadOrBuildClusters(size_t vertices, const std::filesystem::path& file, const std::function<MeshClusters()>& build);

	// What the clusters of a mesh with foliage (Mesh::GetFoliage) are made of
	FoliageSource FoliageSourceOf(const Mesh& mesh);

}
