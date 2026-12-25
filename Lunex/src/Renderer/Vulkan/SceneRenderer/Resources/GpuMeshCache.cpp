#include "stpch.h"
#include "GpuMeshCache.h"

#include "Resources/Mesh/Model.h"
#include "Renderer/Shadows/ShadowLod.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		// Hash of what the GPU copy holds (what an entity writes in its vertices does not count)
		uint64_t ContentHash(const Mesh& mesh) {
			uint64_t a = 1469598103934665603ull ^ mesh.GetVertices().size(), b = 0x9E3779B97F4A7C15ull ^ mesh.GetIndices().size();
			auto mix = [&](const void* data, size_t size) {
				const uint8_t* p = static_cast<const uint8_t*>(data);
				for (size_t i = 0; i < size; i += 8) {
					uint64_t v = 0;
					std::memcpy(&v, p + i, std::min<size_t>(8, size - i));
					a = (a ^ v) * 0x9E3779B97F4A7C15ull; a ^= a >> 29;
					b = (b + v) * 0xC2B2AE3D27D4EB4Full; b ^= b >> 31;
				}
			};
			for (const Vertex& v : mesh.GetVertices()) {
				mix(&v, offsetof(Vertex, EntityID));
				mix(&v.TexCoords1, sizeof(Vertex) - offsetof(Vertex, TexCoords1));
			}
			mix(mesh.GetIndices().data(), mesh.GetIndices().size() * sizeof(uint32_t));
			const bool skinned = mesh.IsSkinned() && mesh.GetBoneIDs().size() == mesh.GetVertices().size();
			if (skinned) {
				mix(mesh.GetBoneIDs().data(), mesh.GetBoneIDs().size() * sizeof(glm::ivec4));
				mix(mesh.GetBoneWeights().data(), mesh.GetBoneWeights().size() * sizeof(glm::vec4));
				mix(mesh.GetBoneIDs2().data(), mesh.GetBoneIDs2().size() * sizeof(glm::ivec4));
				mix(mesh.GetBoneWeights2().data(), mesh.GetBoneWeights2().size() * sizeof(glm::vec4));
			}
			return (a ^ (b * 31)) | 1;
		}
	}

	uint64_t NextMeshKey() { static uint64_t key = 0; return ++key; }

	void GpuMeshCache::Destroy(GPUMesh& g) {
		if (g.Share) {
			if (auto it = m_Shared.find(g.Share); it != m_Shared.end() && --it->second.Users == 0) {
				DestroyBuffer(it->second.Vertices);
				DestroyBuffer(it->second.Indices);
				DestroyBuffer(it->second.Bones);
				DestroyBuffer(it->second.CoarseIndices);
				m_Shared.erase(it);
			}
			g.Vertices = {}; g.Indices = {}; g.Bones = {}; g.CoarseIndices = {};
			g.Share = 0;
			return;
		}
		bool dynamic = false;
		for (Buffer& b : g.Dynamic) { dynamic |= b.Handle != VK_NULL_HANDLE; DestroyBuffer(b); }
		if (!dynamic) DestroyBuffer(g.Vertices);   // (dynamic meshes: alias of one of the buffers above)
		DestroyBuffer(g.Indices);
		DestroyBuffer(g.Bones);
	}

	// = BoneVertex of skin.comp and the skinned vertex input (8 influences)
	Buffer GpuMeshCache::UploadBones(const Mesh& mesh) {
		struct BoneVertex { glm::ivec4 IDs; glm::vec4 Weights; glm::ivec4 IDs2; glm::vec4 Weights2; };
		std::vector<BoneVertex> bones(mesh.GetVertices().size());
		const bool second = mesh.GetBoneIDs2().size() == bones.size();
		for (size_t i = 0; i < bones.size(); i++)
			bones[i] = { mesh.GetBoneIDs()[i], mesh.GetBoneWeights()[i],
				second ? mesh.GetBoneIDs2()[i] : glm::ivec4(0), second ? mesh.GetBoneWeights2()[i] : glm::vec4(0.0f) };
		return UploadStatic(bones.data(), bones.size() * sizeof(BoneVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | RayTracingUsage());
	}

	// Cloth and other meshes rewritten on the CPU: current vertices in this frame's buffer
	GPUMesh* GpuMeshCache::GetDynamic(const Mesh& mesh, uint64_t frame) {
		GPUMesh& g = m_Meshes[&mesh];
		g.MeshID = mesh.GetUniqueID();
		const uint32_t slot = VulkanContext::Get().GetFrameIndex();
		const VkDeviceSize size = mesh.GetVertices().size() * sizeof(Vertex);
		Buffer& b = g.Dynamic[slot];
		if (b.Size < size || g.VertexCount != mesh.GetVertices().size()) {
			DestroyBuffer(b);
			b = CreateHostBuffer(size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | RayTracingUsage());
			g.DynamicVersion[slot] = 0;
		}
		if (g.DynamicVersion[slot] != mesh.GetVertexVersion()) {
			std::memcpy(b.Memory.Mapped, mesh.GetVertices().data(), size);
			g.DynamicVersion[slot] = mesh.GetVertexVersion();
		}
		if (g.IndexVersion != mesh.GetIndexVersion() || g.IndexCount != mesh.GetIndices().size()) {
			DestroyBuffer(g.Indices);
			g.Indices = UploadStatic(mesh.GetIndices().data(), mesh.GetIndices().size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | RayTracingUsage());
			g.Key = NextMeshKey();   // other triangles: other BVH
			g.IndexVersion = mesh.GetIndexVersion();
		}
		// Skinned meshes rewritten on the CPU (shape keys): their bones stay a static buffer
		if (mesh.IsSkinned() && mesh.GetBoneIDs().size() == mesh.GetVertices().size() && (!g.Bones.Handle || g.SkinVersion != mesh.GetSkinVersion())) {
			DestroyBuffer(g.Bones);
			g.Bones = UploadBones(mesh);
		}
		g.SkinVersion = mesh.GetSkinVersion();
		g.Vertices = b;
		g.IndexCount = static_cast<uint32_t>(mesh.GetIndices().size());
		g.VertexCount = mesh.GetVertices().size();
		g.LastUsed = frame;
		return &g;
	}

	GPUMesh* GpuMeshCache::Get(const Mesh& mesh, uint64_t frame) {
		auto it = m_Meshes.find(&mesh);
		// The address of a freed mesh, taken by another one, or a mesh turned dynamic: start over
		// (or new skinning weights: weight paint)
		if (it != m_Meshes.end() && (it->second.MeshID != mesh.GetUniqueID() || mesh.IsDynamic() != (it->second.IndexVersion != 0)
			|| it->second.SkinVersion != mesh.GetSkinVersion())) {
			Destroy(it->second);
			m_Meshes.erase(it);
			it = m_Meshes.end();
		}
		if (mesh.IsDynamic()) return mesh.GetVertices().empty() || mesh.GetIndices().empty() ? nullptr : GetDynamic(mesh, frame);
		if (it != m_Meshes.end()) { it->second.LastUsed = frame; return &it->second; }
		if (mesh.GetVertices().empty() || mesh.GetIndices().empty()) return nullptr;
		GPUMesh g;
		g.MeshID = mesh.GetUniqueID();
		g.SkinVersion = mesh.GetSkinVersion();
		// The same mesh in many entities: one copy (and one BVH)
		g.Share = ContentHash(mesh);
		g.IndexCount = static_cast<uint32_t>(mesh.GetIndices().size());
		g.VertexCount = mesh.GetVertices().size();
		g.LastUsed = frame;
		SharedMesh& shared = m_Shared[g.Share];
		if (shared.Users++ > 0) {
			g.Vertices = shared.Vertices; g.Indices = shared.Indices; g.Bones = shared.Bones;
			g.CoarseIndices = shared.CoarseIndices; g.CoarseIndexCount = shared.CoarseIndexCount; g.CoarseCell = shared.CoarseCell;
			g.Key = shared.Key;
			return &(m_Meshes[&mesh] = g);
		}
		g.Vertices = UploadStatic(mesh.GetVertices().data(), mesh.GetVertices().size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | RayTracingUsage());
		g.Indices = UploadStatic(mesh.GetIndices().data(), mesh.GetIndices().size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | RayTracingUsage());
		if (mesh.IsSkinned() && mesh.GetBoneIDs().size() == mesh.GetVertices().size()) g.Bones = UploadBones(mesh);
		const ShadowLod lod = BuildShadowLod(mesh.GetVertices(), mesh.GetIndices());
		if (!lod.Indices.empty()) {
			g.CoarseIndices = UploadStatic(lod.Indices.data(), lod.Indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
			g.CoarseIndexCount = static_cast<uint32_t>(lod.Indices.size());
			g.CoarseCell = lod.Cell;
		}
		shared.Vertices = g.Vertices; shared.Indices = g.Indices; shared.Bones = g.Bones;
		shared.CoarseIndices = g.CoarseIndices; shared.CoarseIndexCount = g.CoarseIndexCount; shared.CoarseCell = g.CoarseCell;
		shared.Key = g.Key;
		return &(m_Meshes[&mesh] = g);
	}

	const GPUMesh* GpuMeshCache::Keep(const Mesh& mesh, uint64_t frame) {
		const auto it = m_Meshes.find(&mesh);
		if (it == m_Meshes.end() || it->second.MeshID != mesh.GetUniqueID()) return nullptr;
		it->second.LastUsed = frame;
		return &it->second;
	}

	void GpuMeshCache::EvictUnused(uint64_t frame, uint64_t maxAge) {
		for (auto it = m_Meshes.begin(); it != m_Meshes.end();) {
			if (frame - it->second.LastUsed > maxAge) {
				Destroy(it->second);
				it = m_Meshes.erase(it);
			}
			else ++it;
		}
	}

}
