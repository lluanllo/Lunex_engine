#pragma once

/**
 * @file GpuMeshCache.h
 * @brief GPU copies of the scene's meshes. Static meshes with the same contents share one
 * copy (and one BVH in the path tracer); meshes rewritten on the CPU every frame (cloth) get a
 * host-visible buffer per frame in flight. Meshes nobody drew for a while are freed.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Lod/MeshClusters.h"

#include <deque>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace Lunex {
	class Mesh;
}

namespace Lunex::VulkanScene {

	// New identity of a GPU mesh (the path tracer builds one BVH per key)
	uint64_t NextMeshKey();

	// Where each level of detail is in a mesh's LodIndices
	struct LodLevels {
		MeshLods::Level Level[kMaxMeshLods];
		int Count = 0;
	};

	struct GPUMesh {
		Buffer Vertices, Indices, Bones;
		uint64_t Key = NextMeshKey();
		uint64_t MeshID = 0;                  // Mesh::GetUniqueID of the mesh it was made from
		std::weak_ptr<const void> Life;       // of that mesh
		uint64_t SkinVersion = 0;             // Mesh::GetSkinVersion it was made with (weight paint)
		uint32_t IndexCount = 0;
		size_t VertexCount = 0;
		float UvSize = 0.0f;                  // units of the mesh that one repetition of its UV covers (0: it has none)
		uint64_t LastUsed = 0;
		// Meshes rewritten every frame (cloth): one host-visible buffer per frame in flight
		Buffer Dynamic[kFramesInFlight];
		uint64_t DynamicVersion[kFramesInFlight] = {};
		uint64_t IndexVersion = 0;            // != 0: a dynamic mesh
		uint64_t Share = 0;                   // the buffers belong to every mesh with the same contents
		// Coarse triangles for shadow maps (ShadowLod; static meshes): CoarseCell 0 = none
		Buffer CoarseIndices;
		uint32_t CoarseIndexCount = 0;
		float CoarseCell = 0.0f;
		// Levels of detail (MeshLods; static meshes): none until a job has made them
		Buffer LodIndices;
		LodLevels Lods;
		// The mesh in clusters with levels (MeshClusters; static meshes of many triangles): null until a job has made them
		std::shared_ptr<const ClusterRuns> Runs;
		Buffer Clusters, ClusterIndices;
		VkDeviceAddress ClusterAddress = 0;
		Buffer Voxels;                                    // foliage: the bricks its coarser clusters are made of, then their voxels
		VkDeviceAddress BrickAddress = 0, VoxelAddress = 0;
	};

	class GpuMeshCache {
	public:
		// GPU copy of `mesh` for frame `frame` (null: nothing to draw)
		GPUMesh* Get(const Mesh& mesh, uint64_t frame);
		// Its copy counts as used in that frame (null: it has none yet)
		const GPUMesh* Keep(const Mesh& mesh, uint64_t frame);
		// Frees the meshes not drawn in the last `maxAge` frames
		void EvictUnused(uint64_t frame, uint64_t maxAge);
		// Frees the copies of the meshes that do not exist any more. It looks when there are new ones: what is made again with
		// every move of a slider would fill the memory before EvictUnused comes
		void EvictGone();
		// Keys of the copies freed since the last call
		std::vector<uint64_t> TakeFreed() { return std::exchange(m_Freed, {}); }
		// Large static meshes are made into clusters from now on (the device can draw them)
		// From `least` triangles: when that changes, every mesh is made again
		void SetClusters(bool on, size_t least);
		// Meshes (by contents) drawn by groups
		uint32_t CountClustered() const;
		// Uploads a few of the levels of detail the jobs have finished
		void UploadLods();

	private:
		struct SharedMesh { Buffer Vertices, Indices, Bones, CoarseIndices; uint32_t CoarseIndexCount = 0; float CoarseCell = 0.0f, UvSize = 0.0f; uint64_t Key = 0; uint32_t Users = 0; Buffer LodIndices; LodLevels Lods;
			std::shared_ptr<const ClusterRuns> Runs; Buffer Clusters, ClusterIndices; VkDeviceAddress ClusterAddress = 0;
			Buffer Voxels; VkDeviceAddress BrickAddress = 0, VoxelAddress = 0; };
		// What the jobs leave for the main thread (theirs too: it outlives the cache while one runs)
		struct LodResult { uint64_t Share = 0, Key = 0; MeshLods Lods; MeshClusters Clusters; std::shared_ptr<const ClusterRuns> Runs; };
		struct LodInbox { std::mutex Mutex; std::deque<LodResult> Results; };

		GPUMesh* GetDynamic(const Mesh& mesh, uint64_t frame);
		Buffer UploadBones(const Mesh& mesh);
		void ScheduleFoliage(const Mesh& mesh, uint64_t share, uint64_t key);
		void ScheduleLods(const Mesh& mesh, uint64_t share, uint64_t key);
		void Destroy(GPUMesh& g);

		std::unordered_map<const Mesh*, GPUMesh> m_Meshes;
		std::unordered_map<uint64_t, SharedMesh> m_Shared;   // by contents
		std::shared_ptr<LodInbox> m_LodInbox = std::make_shared<LodInbox>();
		std::vector<uint64_t> m_Freed;
		bool m_Added = false;
		bool m_WithClusters = false;
		size_t m_LeastTriangles = kMinClusterMeshTriangles;
	};

}
