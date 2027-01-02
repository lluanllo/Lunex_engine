#include "stpch.h"
#include "GpuMeshCache.h"

#include "Resources/Mesh/Model.h"
#include "Renderer/Vulkan/GpuVertex.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Renderer/Lod/MeshLodSource.h"
#include "Renderer/Lod/MeshVoxels.h"
#include "Renderer/Lod/ClusterCache.h"
#include "Renderer/Shadows/ShadowLod.h"
#include "Core/JobSystem/JobSystem.h"
#include "Log/Log.h"

#include <algorithm>
#include <cmath>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <format>
#include <numeric>

namespace Lunex::VulkanScene {

	namespace {
		constexpr int kLodUploadsPerFrame = 4;

		// Size of a repetition of the UV on the surface: by areas, of some of the triangles
		float MeasureUv(const Mesh& mesh) {
			const auto& vertices = mesh.GetVertices();
			const auto& indices = mesh.GetIndices();
			const size_t triangles = indices.size() / 3, step = std::max<size_t>(1, triangles / 2048);
			double surface = 0.0, uv = 0.0;
			for (size_t t = 0; t < triangles; t += step) {
				const Vertex& a = vertices[indices[t * 3]], &b = vertices[indices[t * 3 + 1]], &c = vertices[indices[t * 3 + 2]];
				const glm::vec2 u = b.TexCoords - a.TexCoords, v = c.TexCoords - a.TexCoords;
				surface += glm::length(glm::cross(b.Position - a.Position, c.Position - a.Position));
				uv += std::abs(u.x * v.y - u.y * v.x);
			}
			return uv > 1e-12 && surface > 0.0 ? static_cast<float>(std::sqrt(surface / uv)) : 0.0f;
		}
	}

	namespace {
		template <typename Shared>
		void TakeClusters(GPUMesh& g, const Shared& from) {
			g.Runs = from.Runs; g.Clusters = from.Clusters; g.ClusterIndices = from.ClusterIndices; g.ClusterAddress = from.ClusterAddress;
			g.Voxels = from.Voxels; g.BrickAddress = from.BrickAddress; g.VoxelAddress = from.VoxelAddress;
			g.Rays = from.Rays;
		}
		VkDeviceAddress AddressOf(const Buffer& b) {
			VkBufferDeviceAddressInfo info{ VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
			info.buffer = b.Handle;
			return vkGetBufferDeviceAddress(VulkanContext::Get().GetDevice(), &info);
		}
	}

	namespace {
		bool AsVoxels(const Mesh& mesh, size_t least) {
			return mesh.GetFoliage() && !mesh.IsSkinned() && mesh.GetIndices().size() / 3 >= least;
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
				DestroyBuffer(it->second.LodIndices);
				DestroyBuffer(it->second.Clusters);
				DestroyBuffer(it->second.ClusterIndices);
				DestroyBuffer(it->second.Voxels);
				m_Freed.push_back(it->second.Key);
				if (it->second.Rays) for (RayVoxels::Made& made : it->second.Rays->Triangles) { DestroyBuffer(made.Vertices); DestroyBuffer(made.Indices); }
				m_Shared.erase(it);
			}
			g.Vertices = {}; g.Indices = {}; g.Bones = {}; g.CoarseIndices = {};
			g.LodIndices = {}; g.Lods = {};
			g.Runs = nullptr; g.Clusters = {}; g.ClusterIndices = {}; g.ClusterAddress = 0;
			g.Voxels = {}; g.BrickAddress = g.VoxelAddress = 0; g.Rays = nullptr;
			g.Share = 0;
			return;
		}
		m_Freed.push_back(g.Key);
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

	// Simplifying takes long: a job makes the levels from a copy of the mesh
	void GpuMeshCache::ScheduleLods(const Mesh& mesh, uint64_t share, uint64_t key) {
		if (!JobSystem::IsInitialized() || mesh.GetIndices().size() / 3 < kMinLodTriangles) return;
		auto source = std::make_shared<LodSource>(LodSourceOf(mesh));
		const bool clusters = m_WithClusters && !mesh.IsSkinned() && source->Indices.size() / 3 >= m_LeastTriangles;
		const std::filesystem::path file = clusters ? ClusterFile(share) : std::filesystem::path();
		JobSystem::Get().ScheduleIdle([inbox = m_LodInbox, source, share, key, clusters, file, least = m_LeastTriangles] {
			LodResult result{ share, key };
			if (clusters) result.Clusters = LoadOrBuildClusters(source->Positions.size(), file, [&] { return BuildMeshClusters(*source, least); });
			if (!result.Clusters.Empty()) {
				result.Lods = LodsOfClusters(result.Clusters, source->Indices.size() / 3);
				result.Runs = std::make_shared<ClusterRuns>(RunsOfClusters(result.Clusters));
			}
			else result.Lods = BuildMeshLods(*source);
			if (result.Lods.Levels.empty() && !result.Runs) return;
			std::scoped_lock lock(inbox->Mutex);
			inbox->Results.push_back(std::move(result));
		});
	}

	// The clusters of foliage. The levels of the mesh, if it has its own, stay as they are: the rays and the crowds use them
	void GpuMeshCache::ScheduleFoliage(const Mesh& mesh, uint64_t share, uint64_t key) {
		if (!JobSystem::IsInitialized()) return;
		auto source = std::make_shared<FoliageSource>(FoliageSourceOf(mesh));
		const std::filesystem::path file = ClusterFile(share);
		JobSystem::Get().ScheduleIdle([inbox = m_LodInbox, source, share, key, file, levels = !mesh.GetLods(), least = m_LeastTriangles] {
			LodResult result{ share, key };
			result.Clusters = LoadOrBuildClusters(source->Mesh.Positions.size(), file, [&] { return BuildVoxelClusters(*source, least); });
			if (!result.Clusters.Empty()) result.Runs = std::make_shared<ClusterRuns>(RunsOfClusters(result.Clusters));
			if (levels) result.Lods = BuildMeshLods(source->Mesh);
			if (result.Lods.Levels.empty() && !result.Runs) return;
			std::scoped_lock lock(inbox->Mutex);
			inbox->Results.push_back(std::move(result));
		});
	}

	void GpuMeshCache::UploadLods() {
		m_RayTriangles = 0;
		for (int uploaded = 0; uploaded < kLodUploadsPerFrame;) {
			LodResult result;
			{
				std::scoped_lock lock(m_LodInbox->Mutex);
				if (m_LodInbox->Results.empty()) return;
				result = std::move(m_LodInbox->Results.front());
				m_LodInbox->Results.pop_front();
			}
			const auto it = m_Shared.find(result.Share);
			if (it == m_Shared.end() || it->second.Key != result.Key) continue;   // freed while its job ran
			SharedMesh& shared = it->second;
			if (!result.Lods.Levels.empty()) shared.LodIndices = UploadStatic(result.Lods.Indices.data(), result.Lods.Indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | RayTracingUsage());
			if (result.Runs) {
				const MeshClusters& c = result.Clusters;
				shared.Clusters = UploadStatic(c.Clusters.data(), c.Clusters.size() * sizeof(MeshCluster), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
				shared.ClusterIndices = UploadStatic(c.Indices.data(), c.Indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | RayTracingUsage());
				const size_t bricks = c.Bricks.size() * sizeof(VoxelBrick);
				if (bricks) {
					std::vector<uint8_t> both(bricks + c.Voxels.size() * sizeof(MeshVoxel));
					std::memcpy(both.data(), c.Bricks.data(), bricks);
					std::memcpy(both.data() + bricks, c.Voxels.data(), both.size() - bricks);
					shared.Voxels = UploadStatic(both.data(), both.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
				}
				if (shared.Clusters.Memory.IsValid() && shared.ClusterIndices.Memory.IsValid() && (!bricks || shared.Voxels.Memory.IsValid())) {
					shared.ClusterAddress = AddressOf(shared.Clusters);
					if (bricks) { shared.BrickAddress = AddressOf(shared.Voxels); shared.VoxelAddress = shared.BrickAddress + bricks; }
					shared.Runs = result.Runs;
					if (bricks && VulkanPathTracer::IsSupported()) {
						shared.Rays = std::make_shared<RayVoxels>();
						shared.Rays->Levels = LevelsOfVoxels(c);
						shared.Rays->Triangles.resize(shared.Rays->Levels.size());
						shared.Rays->Bricks = std::move(result.Clusters.Bricks);
						shared.Rays->Voxels = std::move(result.Clusters.Voxels);
					}
				}
			}
			if (!result.Lods.Levels.empty()) shared.Lods.Count = static_cast<int>(result.Lods.Levels.size());   // (or those the mesh came with)
			std::copy(result.Lods.Levels.begin(), result.Lods.Levels.end(), shared.Lods.Level);
			for (auto& [mesh, g] : m_Meshes)
				if (g.Share == result.Share) {
					g.LodIndices = shared.LodIndices; g.Lods = shared.Lods;
					TakeClusters(g, shared);
				}
			uploaded++;
		}
	}

	// Cloth and other meshes rewritten on the CPU: current vertices in this frame's buffer
	GPUMesh* GpuMeshCache::GetDynamic(const Mesh& mesh, uint64_t frame) {
		GPUMesh& g = m_Meshes[&mesh];
		g.MeshID = mesh.GetUniqueID();
		const uint32_t slot = VulkanContext::Get().GetFrameIndex();
		const VkDeviceSize size = mesh.GetVertices().size() * sizeof(GpuVertex);
		Buffer& b = g.Dynamic[slot];
		if (b.Size < size || g.VertexCount != mesh.GetVertices().size()) {
			DestroyBuffer(b);
			b = CreateHostBuffer(size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | RayTracingUsage());
			g.DynamicVersion[slot] = 0;
		}
		if (g.DynamicVersion[slot] != mesh.GetVertexVersion()) {
			PackVertices(mesh.GetVertices().data(), mesh.GetVertices().size(), static_cast<GpuVertex*>(b.Memory.Mapped));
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
		m_Added = true;
		GPUMesh g;
		g.MeshID = mesh.GetUniqueID();
		g.Life = mesh.GetLife();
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
			g.UvSize = shared.UvSize;
			g.LodIndices = shared.LodIndices; g.Lods = shared.Lods;
			TakeClusters(g, shared);
			return &(m_Meshes[&mesh] = g);
		}
		g.Vertices = UploadStatic(PackVertices(mesh.GetVertices()).data(), mesh.GetVertices().size() * sizeof(GpuVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | RayTracingUsage());
		g.Indices = UploadStatic(mesh.GetIndices().data(), mesh.GetIndices().size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | RayTracingUsage());
		if (mesh.IsSkinned() && mesh.GetBoneIDs().size() == mesh.GetVertices().size()) g.Bones = UploadBones(mesh);
		const ShadowLod lod = mesh.GetLods() ? ShadowLod{} : BuildShadowLod(mesh.GetVertices(), mesh.GetIndices());
		if (!lod.Indices.empty()) {
			g.CoarseIndices = UploadStatic(lod.Indices.data(), lod.Indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
			g.CoarseIndexCount = static_cast<uint32_t>(lod.Indices.size());
			g.CoarseCell = lod.Cell;
		}
		shared.Vertices = g.Vertices; shared.Indices = g.Indices; shared.Bones = g.Bones;
		shared.CoarseIndices = g.CoarseIndices; shared.CoarseIndexCount = g.CoarseIndexCount; shared.CoarseCell = g.CoarseCell;
		shared.Key = g.Key;
		shared.UvSize = g.UvSize = MeasureUv(mesh);
		if (const Ref<const MeshLods>& own = mesh.GetLods()) {
			g.LodIndices = shared.LodIndices = UploadStatic(own->Indices.data(), own->Indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | RayTracingUsage());
			shared.Lods.Count = static_cast<int>(std::min<size_t>(own->Levels.size(), kMaxMeshLods));
			std::copy_n(own->Levels.begin(), shared.Lods.Count, shared.Lods.Level);
			g.Lods = shared.Lods;
		}
		if (m_WithClusters && AsVoxels(mesh, m_LeastTriangles)) ScheduleFoliage(mesh, g.Share, g.Key);
		else if (!mesh.GetLods()) ScheduleLods(mesh, g.Share, g.Key);
		return &(m_Meshes[&mesh] = g);
	}

	const RayVoxels::Made* GpuMeshCache::RayLevel(const GPUMesh& g, float scale, float distance, float pixelsPerUnit, float maxPixels, size_t most) {
		constexpr uint32_t kMade = 400'000;   // triangles in a frame, after the first level
		if (!g.Rays || !(maxPixels > 0.0f) || !(distance > 0.0f)) return nullptr;
		RayVoxels& rays = *g.Rays;
		for (size_t i = rays.Levels.size(); i-- > 0;) {
			const VoxelLevel& level = rays.Levels[i];
			if (level.Error * scale * pixelsPerUnit > maxPixels * distance) continue;
			if (level.Voxels >= most) return nullptr;   // (the finer ones have more)
			RayVoxels::Made& made = rays.Triangles[i];
			if (made.Count) return &made;
			if (m_RayTriangles && m_RayTriangles + level.Voxels > kMade) return nullptr;
			m_RayTriangles += level.Voxels;
			const std::vector<Vertex> vertices = VoxelTriangles(rays.Bricks, rays.Voxels, level);
			std::vector<uint32_t> indices(vertices.size());
			std::iota(indices.begin(), indices.end(), 0u);
			made.Vertices = UploadStatic(PackVertices(vertices).data(), vertices.size() * sizeof(GpuVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | RayTracingUsage());
			made.Indices = UploadStatic(indices.data(), indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | RayTracingUsage());
			if (!made.Vertices.Memory.IsValid() || !made.Indices.Memory.IsValid()) { DestroyBuffer(made.Vertices); DestroyBuffer(made.Indices); return nullptr; }
			made.Count = static_cast<uint32_t>(indices.size());
			made.Key = NextMeshKey();
			return &made;
		}
		return nullptr;
	}

	const GPUMesh* GpuMeshCache::Keep(const Mesh& mesh, uint64_t frame) {
		const auto it = m_Meshes.find(&mesh);
		if (it == m_Meshes.end() || it->second.MeshID != mesh.GetUniqueID()) return nullptr;
		it->second.LastUsed = frame;
		return &it->second;
	}

	void GpuMeshCache::SetClusters(bool on, size_t least) {
		m_WithClusters = on;
		if (least == m_LeastTriangles) return;
		m_LeastTriangles = least;
		// (the buffers wait for the frames that use them; what a job still brings is of a key that is gone)
		for (auto& [mesh, g] : m_Meshes) Destroy(g);
		m_Meshes.clear();
	}

	uint32_t GpuMeshCache::CountClustered() const {
		return static_cast<uint32_t>(std::count_if(m_Shared.begin(), m_Shared.end(), [](const auto& s) { return s.second.Runs != nullptr; }));
	}

	void GpuMeshCache::EvictGone() {
		if (!std::exchange(m_Added, false)) return;
		for (auto it = m_Meshes.begin(); it != m_Meshes.end();) {
			if (it->second.IndexVersion == 0 && it->second.Life.expired()) {   // (dynamic ones are told apart by GetDynamic)
				Destroy(it->second);
				it = m_Meshes.erase(it);
			}
			else ++it;
		}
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
