#pragma once

/**
 * @file AccelerationStructures.h
 * @brief Bottom level structures of the path tracer: one per mesh (compacted a few frames after
 * its build), one per skinned instance (refitted, rebuilt when it degraded), structures of their
 * own for meshes whose alpha depends on the UV (with an opacity micromap). Unused ones are purged.
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

#include <glm/glm.hpp>

#include <unordered_map>
#include <vector>

namespace Lunex::PathTrace {

	struct Blas {
		VkAccelerationStructureKHR AS = VK_NULL_HANDLE;
		Buf Storage;
		VkDeviceAddress Address = 0;
		uint64_t LastUsed = 0, Built = 0, Version = 0;
		uint64_t Mesh = 0;                    // GPUMesh::Key of the mesh it is of
		uint32_t Updates = 0, Triangles = 0;
		Buf Vertices, Indices;                // of its own (refined), else those of the mesh
		bool Refined = false;                 // looked at
		// Opacity micromap (alpha that depends on the UV): 0 = not looked at, 1 = waiting, 2 = there, -1 = no
		int OmmState = 0;
		uint64_t FirstUsed = 0;
		VkMicromapEXT Omm = VK_NULL_HANDLE;
		Buf OmmStorage, OmmIndices;
		VkDeviceSize UpdateScratch = 0;
		int Query = -1;                       // waiting for its compacted size
		uint64_t QueryFrame = 0;
	};

	// Posed vertices of a skinned instance (this frame and the last) and its structure
	struct SkinnedMesh {
		Buf Vertices[2];
		int Current = 0;
		Blas Bvh;
		uint64_t MeshKey = 0, LastFrame = 0;
		uint32_t VertexCount = 0;
		uint64_t PoseHash = 0;
		bool HasPrevious = false;
		int Lod = -1;                         // level of the mesh in its structure (-1: whole)
		uint32_t Waited = 0;                  // frames a coarser level has been enough
		// Traversal Quality Debt: what the updates since the last build are thought to have cost the rays (ms)
		float Debt = 0.0f;
		std::vector<glm::vec3> Built;         // the middle of the mesh in every bone, in the pose of the last build
	};

	class AccelerationStructures {
	public:
		void Create();
		// Scratch memory is reused from the start; what is built is stamped with `tick`
		void BeginFrame(uint64_t tick);

		Blas& MeshBlas(uint64_t key) { return m_Meshes[key]; }
		Blas* FindMeshBlas(uint64_t key) { const auto it = m_Meshes.find(key); return it != m_Meshes.end() ? &it->second : nullptr; }
		SkinnedMesh& Skin(uint64_t key) { return m_Skins[key]; }

		// Builds (or refits, when `update` and it can) the structure of a triangle mesh
		void BuildMesh(VkCommandBuffer cmd, Blas& blas, VkBuffer vertices, VkBuffer indices, uint32_t vertexCount, uint32_t indexCount, bool dynamic, bool update, uint32_t firstIndex = 0);
		// A box from -0.5 to 0.5, that no ray hits by itself: shaders look for those around a point (decals)
		const Blas& UnitBox(VkCommandBuffer cmd);
		// Frees the structure (its own vertices stay)
		void DropBlas(Blas& b);
		// `target` becomes `made` (built elsewhere, e.g. with an opacity micromap)
		void Replace(Blas& target, const Blas& made);
		// Scratch of a build, from the frame's buffer
		VkDeviceAddress ScratchFor(VkCommandBuffer cmd, VkDeviceSize size);

		// Structures built this frame: their compacted size is known a few frames later
		void QueryCompactedSizes(VkCommandBuffer cmd, const std::vector<Blas*>& fresh);
		// Structures built a few frames ago are copied to their compacted size
		void Compact(VkCommandBuffer cmd);
		void Purge(uint64_t tick);
		// The structures of meshes that are gone (GPUMesh::Key), without waiting for Purge
		void Forget(const std::vector<uint64_t>& meshes);

		// Of the contents of the bottom level structures (a top level structure built with another is out of date)
		uint64_t GetGeneration() const { return m_Generation; }
		uint32_t GetCount() const { return static_cast<uint32_t>(m_Meshes.size() + m_Skins.size()); }
		uint64_t GetBytes() const { return m_BlasBytes; }

	private:
		void Build(VkCommandBuffer cmd, Blas& blas, const VkAccelerationStructureGeometryKHR& geometry, uint32_t primitives, uint32_t offset, bool dynamic, bool update);

		std::unordered_map<uint64_t, Blas> m_Meshes;
		std::unordered_map<uint64_t, SkinnedMesh> m_Skins;
		VkQueryPool m_CompactQueries = VK_NULL_HANDLE;
		std::vector<int> m_FreeQueries;
		Buf m_Scratch;
		VkDeviceSize m_ScratchUsed = 0;
		uint64_t m_BlasBytes = 0;
		uint64_t m_Tick = 0, m_Generation = 0;
	};

}
