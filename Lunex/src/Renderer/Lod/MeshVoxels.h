#pragma once

/**
 * @file MeshVoxels.h
 * @brief Clusters for foliage. Simplifying triangles does nothing for a crown, where every leaf is loose: it loses them or
 * keeps them all. So its coarser clusters are not triangles but bricks of 4 x 4 x 4 voxels, twice as large at each level.
 * A voxel is there with the odds that a ray meets what it holds, so a crown lets the same light through from any
 * distance, and it keeps one point of the surface (its normal, image coordinates and colors): the voxels of a place have
 * the normals its leaves had. Space is cut in cells, and all that is in a cell changes at once. Pure CPU, any thread.
 */

#include "Renderer/Lod/MeshClusters.h"
#include "Resources/Mesh/VertexData.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	inline constexpr uint32_t kClusterBricks = 128;
	inline constexpr int kCellVoxels = 16;       // a side

	struct Foliage {
		float Voxel = 0.0f;                      // size of the smallest ones, mesh units (0: from the size of its triangles)
		float Cover = 1.0f;                      // how much of its triangles is there (leaves cut out of an image)
		float Fine = 1.0f;                       // how much smaller on screen: a bare twig is a row of dots where leaves are a crown
	};

	struct FoliageSource {
		LodSource Mesh;
		std::vector<glm::vec2> UV1s;             // these two may be empty
		std::vector<glm::vec4> Colors;
		// The same with fewer triangles, over the same vertices, and how much its surface moved. May be empty
		std::vector<uint32_t> Middle;
		float MiddleError = 0.0f;
		Foliage Of;
	};

	// Empty: too small, or its indices are wrong. MeshClusters::TriangleClusters says where the bricks begin
	MeshClusters BuildVoxelClusters(const FoliageSource& source, size_t least = kMinClusterMeshTriangles);

	// ---- The voxels of one size, for what draws the whole mesh at one level: rays, OpenGL ----

	struct VoxelLevel {
		uint32_t FirstBrick = 0, Bricks = 0;     // MeshClusters::Bricks; their corners are the indices 6 * brick... from FirstIndex
		uint32_t FirstIndex = 0, Voxels = 0;
		float Size = 0.0f, Error = 0.0f;         // mesh units
	};
	std::vector<VoxelLevel> LevelsOfVoxels(const MeshClusters& clusters);
	// A level as loose triangles, one for each voxel, turned as the leaf that is in it: as many rays meet them. Three
	// vertices each, in order. For rays, that want triangles and no holes in them
	std::vector<Vertex> VoxelTriangles(const std::vector<VoxelBrick>& bricks, const std::vector<MeshVoxel>& voxels, const VoxelLevel& level);

}
