#pragma once

/**
 * @file GpuMeshCache.h
 * @brief GPU copies of the scene's meshes. Static meshes with the same contents share one
 * copy (and one BVH in the path tracer); meshes rewritten on the CPU every frame (cloth) get a
 * host-visible buffer per frame in flight. Meshes nobody drew for a while are freed.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"

#include <unordered_map>

namespace Lunex {
	class Mesh;
}

namespace Lunex::VulkanScene {

	// New identity of a GPU mesh (the path tracer builds one BVH per key)
	uint64_t NextMeshKey();

	struct GPUMesh {
		Buffer Vertices, Indices, Bones;
		uint64_t Key = NextMeshKey();
		uint64_t MeshID = 0;                  // Mesh::GetUniqueID of the mesh it was made from
		uint64_t SkinVersion = 0;             // Mesh::GetSkinVersion it was made with (weight paint)
		uint32_t IndexCount = 0;
		size_t VertexCount = 0;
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
	};

	class GpuMeshCache {
	public:
		// GPU copy of `mesh` for frame `frame` (null: nothing to draw)
		GPUMesh* Get(const Mesh& mesh, uint64_t frame);
		// Its copy counts as used in that frame (null: it has none yet)
		const GPUMesh* Keep(const Mesh& mesh, uint64_t frame);
		// Frees the meshes not drawn in the last `maxAge` frames
		void EvictUnused(uint64_t frame, uint64_t maxAge);

	private:
		struct SharedMesh { Buffer Vertices, Indices, Bones, CoarseIndices; uint32_t CoarseIndexCount = 0; float CoarseCell = 0.0f; uint64_t Key = 0; uint32_t Users = 0; };

		GPUMesh* GetDynamic(const Mesh& mesh, uint64_t frame);
		Buffer UploadBones(const Mesh& mesh);
		void Destroy(GPUMesh& g);

		std::unordered_map<const Mesh*, GPUMesh> m_Meshes;
		std::unordered_map<uint64_t, SharedMesh> m_Shared;   // by contents
	};

}
