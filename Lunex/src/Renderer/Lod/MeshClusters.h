#pragma once

/**
 * @file MeshClusters.h
 * @brief A mesh cut into clusters of up to 128 triangles, with coarser clusters over them until a few are left: each view
 * draws the coarsest ones whose error it cannot see, so a mesh costs what it covers on screen and not what it has. Groups
 * of clusters are simplified together with their shared border kept, and all the clusters of a group change at once: any
 * cut is watertight. The triangles use the vertices of the mesh. Pure CPU; the choice itself is in clusters.glsl.
 */

#include "Renderer/Lod/MeshLods.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <vector>

namespace Lunex {

	inline constexpr size_t kClusterTriangles = 128;
	inline constexpr size_t kMinClusterMeshTriangles = 4096;   // smaller meshes have their levels (MeshLods)

	// As the GPU reads it (clusters.glsl)
	struct MeshCluster {
		glm::vec4 Bounds{ 0.0f };         // sphere around its triangles
		// It is drawn when its own error cannot be seen and that of what replaces it can. Both are of a whole group, with the
		// sphere that contains it: the clusters of a group decide the same
		glm::vec4 Own{ 0.0f };            // sphere of the group it was simplified from (the mesh's own triangles: Error 0)
		glm::vec4 Coarser{ 0.0f };        // sphere of the group it is in
		float OwnError = 0.0f, CoarserError = 0.0f;   // mesh units. CoarserError is FLT_MAX in the last ones
		uint32_t FirstIndex = 0, IndexCount = 0;
	};
	static_assert(sizeof(MeshCluster) == 64);

	// Foliage seen from far (MeshVoxels.h): 4 x 4 x 4 voxels, those there are. As the GPU reads it (raster/voxel/voxel.glsl)
	struct VoxelBrick {
		glm::vec3 Min{ 0.0f };
		float Size = 0.0f;                // of a voxel
		uint32_t Mask[2]{};               // bit x + 4 y + 16 z
		uint32_t First = 0;               // of its voxels, one for each bit that is set
		float Sway = 0.0f;                // meters a wind of 12 m/s takes it (Nature/Builder.h)
	};
	static_assert(sizeof(VoxelBrick) == 32);
	// A point of the surface that is in it
	struct MeshVoxel { uint32_t Normal = 0, UV = 0, UV1 = 0, Color[2]{}; };   // octahedral, then half floats
	static_assert(sizeof(MeshVoxel) == 20);

	struct MeshClusters {
		std::vector<MeshCluster> Clusters;
		std::vector<uint32_t> Indices;    // of the mesh's vertices, cluster by cluster
		// Foliage: from this cluster on they are bricks, and their indices the four corners of each one
		uint32_t TriangleClusters = 0;
		std::vector<VoxelBrick> Bricks;
		std::vector<MeshVoxel> Voxels;
		uint32_t FinestCount = 0;         // clusters of the mesh's own triangles: no cut has more
		int Levels = 0;

		bool Empty() const { return Clusters.empty(); }
	};

	// Empty: too small, or its indices are wrong. Seconds for millions of triangles
	MeshClusters BuildMeshClusters(const LodSource& source, size_t least = kMinClusterMeshTriangles);

	// Whether a view that sees `pixelsPerUnit` pixels in a unit at distance 1 draws the cluster, as the GPU decides it.
	// `orthographic`: the same size at any distance
	bool DrawsCluster(const MeshCluster& cluster, const glm::vec3& eye, float pixelsPerUnit, float maxPixels, bool orthographic = false);
	// The triangles whose error is `error` at most everywhere: a discrete level
	std::vector<uint32_t> ClusterTriangles(const MeshClusters& clusters, float error);
	// Discrete levels out of the same clusters, for what cannot choose by cluster (crowds, rays without the extension)
	MeshLods LodsOfClusters(const MeshClusters& clusters, size_t triangles);

	// ---- Choosing on the GPU: what the CPU can leave out first, and how much room the answer needs ----

	inline constexpr uint32_t kClusterRun = 64;   // clusters the GPU tests in one go
	inline constexpr int kClusterCounts = 48;

	// What sees the mesh, in the world: a camera, a cascade of the sun or a tile of a light
	struct ClusterView {
		glm::vec3 Eye{ 0.0f };
		float PixelsPerUnit = 1.0f, MaxPixels = 1.0f;   // at distance 1; the error it may show
		bool Orthographic = false;
		static constexpr int kMostPlanes = 12;
		glm::vec4 Planes[kMostPlanes]{};                // inside: dot(xyz, p) + w >= 0
		int PlaneCount = 0;
	};

	struct ClusterRun {
		glm::vec4 Bounds{ 0.0f };                 // sphere around all that its clusters look at
		float MinError = 0.0f, MaxError = 0.0f;   // the least of its clusters' own, the most of what replaces them
		uint32_t First = 0, Count = 0;
	};

	struct ClusterRuns {
		std::vector<ClusterRun> Runs;
		size_t VoxelRuns = 0;                 // the first one of bricks (none: how many there are)
		glm::vec4 Bounds{ 0.0f };             // around them all
		float Errors[kClusterCounts]{};       // Counts[i]: the most clusters of a cut whose error is Errors[i] or more
		uint32_t Counts[kClusterCounts]{};

		// The most clusters a view draws of a mesh whose nearest point may show `error` (mesh units)
		uint32_t MostAt(float error) const;
	};
	ClusterRuns RunsOfClusters(const MeshClusters& clusters);

	// Appends the runs with some cluster that may be drawn; the most clusters that will be. `scale`: the largest of `model`
	uint32_t RunsInView(const ClusterRuns& runs, const glm::mat4& model, float scale, const ClusterView& view, std::vector<uint32_t>& out);

	// A file of its own: building takes long. False: there is none, or it is of another version
	bool SaveMeshClusters(const std::filesystem::path& path, const MeshClusters& clusters);
	bool LoadMeshClusters(const std::filesystem::path& path, MeshClusters& clusters);
	// Deletes the files of a folder that were written or read the longest ago, until the rest is `most` bytes. How many went
	size_t TrimMeshClusters(const std::filesystem::path& folder, uint64_t most);

}
