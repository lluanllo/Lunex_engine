#include "stpch.h"
#include "DrawBatches.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuMeshCache.h"
#include "Renderer/Shadows/ShadowLod.h"
#include "Renderer/Quality.h"

#include <algorithm>
#include <tuple>
#include <utility>

namespace Lunex::VulkanScene {

	namespace {
		// What the draws of one call have in common. The mesh is compared by GPUMesh::Key: entities with
		// their own copy of the same mesh share its buffers, and the key
		using MaterialKey = std::tuple<VkPipeline, bool, VkDescriptorSet, int, uint32_t, uint64_t, int>;   // pipeline, skinned, textures, material, params, mesh, lod
		// (material, textures and params only of those with holes)
		using CasterKey = std::tuple<bool, VkPipeline, VkDescriptorSet, int, uint32_t, uint64_t, int>;     // skinned, holes, textures, material, params, mesh, lod

		// Appends the batches of `entries` (key, item of the list whose instances start at `base`): equal keys together
		template<typename Key, typename Lod>
		void Batch(std::vector<std::pair<Key, uint32_t>>& entries, const std::vector<DrawItem>& items, uint32_t base, Lod&& lod, const SceneFrameData& data,
			DrawLists& lists, std::vector<DrawBatch>& batches) {
			std::sort(entries.begin(), entries.end());
			bool alone = true;   // the last batch is a crowd's (or there is none)
			for (size_t i = 0; i < entries.size(); i++) {
				if (const int crowd = items[entries[i].second].Crowd; crowd >= 0) {
					batches.push_back({ entries[i].second, data.Crowds[crowd].Count, lists.CrowdIndices[crowd], lod(entries[i].first) });
					alone = true;
					continue;
				}
				if (std::exchange(alone, false) || entries[i].first != entries[i - 1].first)
					batches.push_back({ entries[i].second, 0, static_cast<uint32_t>(lists.Indices.size()), lod(entries[i].first) });
				batches.back().Count++;
				lists.Indices.push_back(base + entries[i].second);
			}
		}

		uint32_t AddInstances(const std::vector<DrawItem>& items, DrawLists& lists) {
			const uint32_t base = static_cast<uint32_t>(lists.Instances.size());
			for (const DrawItem& d : items) lists.Instances.push_back({ d.Model, glm::ivec4(d.Entity, d.BoneOffset, d.PrevModel, d.PrevBones) });
			return base;
		}

		CasterKey KeyOfCaster(const DrawItem& d, float texel) {
			const float scale = ModelScale(d.Model);
			int lod = kLodFull;
			if (d.Clusters) lod = kLodClusters;
			else
			// (the coarse triangles do not keep where the image goes)
			if (!d.CutSun && UseShadowLod(d.Mesh->CoarseCell, scale, texel)) lod = kLodCoarse;
			// (a level that moves the surface at most half a texel)
			else if (Quality::Get().Detail > 0.0f) lod = ChooseLod(d.Mesh->Lods.Level, d.Mesh->Lods.Count, scale, 1.0f, 1.0f, (d.Crowd >= 0 ? 2.0f : 0.5f) * texel);
			if (!d.CutSun) return { d.Skinned, VK_NULL_HANDLE, VK_NULL_HANDLE, 0, 0u, d.Mesh->Key, lod };
			return { d.Skinned, d.CutSun, d.Textures, d.Material, d.ParamsOffset, d.Mesh->Key, lod };
		}
	}

	void BuildDrawLists(DrawLists& lists, const SceneFrameData& data, const SunShadowFit* sun, const LocalShadowLayout& layout, const LocalShadowWork& work) {
		lists.Clear();
		lists.Instances.reserve(data.Draws.size() + data.Transparent.size() + data.Casters.size());

		// The crowds: their instances come after everybody's, and every pass draws the same indices
		lists.FirstCrowd = static_cast<uint32_t>(data.Draws.size() + data.Transparent.size() + data.Casters.size());
		lists.Indices.reserve(data.CrowdInstances);
		for (const MeshCrowd& crowd : data.Crowds) {
			lists.CrowdIndices.push_back(static_cast<uint32_t>(lists.Indices.size()));
			for (uint32_t i = 0; i < crowd.Count; i++) lists.Indices.push_back(lists.FirstCrowd + crowd.First + i);
		}

		const uint32_t opaque = AddInstances(data.Draws, lists);
		std::vector<std::pair<MaterialKey, uint32_t>> draws;
		draws.reserve(data.Draws.size());
		for (uint32_t i = 0; i < data.Draws.size(); i++) {
			const DrawItem& d = data.Draws[i];
			draws.push_back({ { d.Pipeline, d.Skinned, d.Textures, d.Material, d.ParamsOffset, d.Mesh->Key, d.Clusters ? kLodClusters : d.Lod }, i });
		}
		Batch(draws, data.Draws, opaque, [](const MaterialKey& key) { return std::get<6>(key); }, data, lists, lists.Opaque);

		// Blended: back to front as sorted, one call each
		const uint32_t transparent = AddInstances(data.Transparent, lists);
		for (uint32_t i = 0; i < data.Transparent.size(); i++) {
			if (const int crowd = data.Transparent[i].Crowd; crowd >= 0) {
				lists.Transparent.push_back({ i, data.Crowds[crowd].Count, lists.CrowdIndices[crowd], data.Transparent[i].Lod });
				continue;
			}
			lists.Transparent.push_back({ i, 1, static_cast<uint32_t>(lists.Indices.size()), data.Transparent[i].Lod });
			lists.Indices.push_back(transparent + i);
		}

		const uint32_t casters = AddInstances(data.Casters, lists);
		const auto casterLod = [](const CasterKey& key) { return std::get<6>(key); };
		std::vector<std::pair<CasterKey, uint32_t>> entries;
		entries.reserve(data.Casters.size());
		if (sun) {
			for (int c = 0; c < sun->Count; c++) {
				entries.clear();
				for (uint32_t i = 0; i < data.Casters.size(); i++) {
					const DrawItem& d = data.Casters[i];
					if (sun->Touches(c, d.BoundsCenter, d.BoundsRadius, !d.BoundsAtRest)) entries.push_back({ KeyOfCaster(d, sun->Texel[c]), i });
				}
				Batch(entries, data.Casters, casters, casterLod, data, lists, lists.Sun[c]);
			}
		}

		const auto tiles = [&](const std::vector<LocalShadowWork::Tile>& planned, std::vector<std::vector<DrawBatch>>& out) {
			out.resize(planned.size());
			for (size_t t = 0; t < planned.size(); t++) {
				const LocalShadowLayout::Owner& owner = layout.Owners[planned[t].Index];
				entries.clear();
				for (uint32_t i : planned[t].Casters) {
					const DrawItem& d = data.Casters[i];
					// Texels at the caster's nearest side to the light
					const float distance = std::max(glm::length(d.BoundsCenter - owner.LightPos) - d.BoundsRadius, 0.05f);
					entries.push_back({ KeyOfCaster(d, owner.TexelSlope * distance), i });
				}
				Batch(entries, data.Casters, casters, casterLod, data, lists, out[t]);
			}
		};
		tiles(work.Static, lists.StaticTiles);
		tiles(work.Moving, lists.MovingTiles);
	}

}
