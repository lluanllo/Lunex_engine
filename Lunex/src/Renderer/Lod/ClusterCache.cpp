#include "stpch.h"
#include "ClusterCache.h"

#include "Log/Log.h"
#include "Project/Project.h"
#include "Renderer/Lod/MeshLodSource.h"
#include "Renderer/Lod/MeshVoxels.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <format>

namespace Lunex {

	namespace {
		constexpr uint64_t kMostKept = 2ull << 30, kTrimEvery = 128ull << 20;   // bytes of those files, and written until they are counted again
		constexpr double kWorthKeeping = 0.25;   // seconds: clusters that took longer are kept in a file
	}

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
		if (const Foliage* foliage = mesh.GetFoliage()) mix(foliage, sizeof(*foliage));
		return (a ^ (b * 31)) | 1;
	}

	std::filesystem::path ClusterFile(uint64_t content) {
		return Project::GetActive() ? Project::GetActiveProjectDirectory() / "Cache" / "Geometry" / std::format("{:016x}.lcl", content) : std::filesystem::path();
	}

	MeshClusters LoadOrBuildClusters(size_t vertices, const std::filesystem::path& file, const std::function<MeshClusters()>& build) {
		MeshClusters clusters;
		if (!file.empty() && LoadMeshClusters(file, clusters) && !clusters.Empty()) {
			// (it was made of the same mesh: its name is a hash of what it holds)
			// (the indices of the bricks, that come after the others, are of their corners)
			const size_t bricks = clusters.Bricks.empty() ? clusters.Indices.size() : clusters.Bricks.size() <= clusters.Indices.size() / 6 ? clusters.Indices.size() - clusters.Bricks.size() * 6 : 0;
			const bool fits = std::all_of(clusters.Indices.begin(), clusters.Indices.begin() + static_cast<std::ptrdiff_t>(bricks), [&](uint32_t i) { return i < vertices; })
				&& std::all_of(clusters.Indices.begin() + static_cast<std::ptrdiff_t>(bricks), clusters.Indices.end(), [&](uint32_t i) { return i < clusters.Bricks.size() * 4; });
			if (fits) {
				std::error_code ec;
				std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now(), ec);   // (the ones not used go first)
				return clusters;
			}
		}
		const auto start = std::chrono::steady_clock::now();
		clusters = build();
		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		if (clusters.Empty() || seconds <= kWorthKeeping || file.empty()) return clusters;
		if (!SaveMeshClusters(file, clusters)) { LNX_LOG_WARN("Clusters: could not write {0}", file.string()); return clusters; }
		// Editing a plant leaves a file for each of its shapes
		static std::atomic<uint64_t> s_Written{ kTrimEvery };
		std::error_code ec;
		if (const uint64_t size = std::filesystem::file_size(file, ec); !ec && s_Written.fetch_add(size) + size >= kTrimEvery) {
			s_Written = 0;
			if (const size_t gone = TrimMeshClusters(file.parent_path(), kMostKept)) LNX_LOG_INFO("Clusters: {0} files not used for long deleted from the cache", gone);
		}
		return clusters;
	}

	FoliageSource FoliageSourceOf(const Mesh& mesh) {
		FoliageSource source;
		source.Mesh = LodSourceOf(mesh);
		source.Of = *mesh.GetFoliage();
		source.UV1s.reserve(mesh.GetVertices().size());
		source.Colors.reserve(mesh.GetVertices().size());
		for (const Vertex& v : mesh.GetVertices()) { source.UV1s.push_back(v.TexCoords1); source.Colors.push_back(v.Color); }
		if (const Ref<const MeshLods>& own = mesh.GetLods(); own && !own->Levels.empty()) {
			const MeshLods::Level& level = own->Levels.front();
			source.Middle.assign(own->Indices.begin() + level.First, own->Indices.begin() + level.First + level.Count);
			source.MiddleError = level.Error;
		}
		return source;
	}

}
