#include "stpch.h"
#include "DrawBatches.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuMeshCache.h"
#include "Renderer/Shadows/ShadowLod.h"

#include <algorithm>
#include <tuple>

namespace Lunex::VulkanScene {

	namespace {
		// What the draws of one call have in common. The mesh is compared by GPUMesh::Key: entities with
		// their own copy of the same mesh share its buffers, and the key
		using MaterialKey = std::tuple<VkPipeline, bool, VkDescriptorSet, int, uint32_t, uint64_t>;   // pipeline, skinned, textures, material, params, mesh
		using CasterKey = std::tuple<bool, uint64_t, bool>;                                           // skinned, mesh, coarse

		// Appends the batches of `entries` (key, item of the list whose instances start at `base`): equal keys together
		template<typename Key, typename Coarse>
		void Batch(std::vector<std::pair<Key, uint32_t>>& entries, uint32_t base, Coarse&& coarse, DrawLists& lists, std::vector<DrawBatch>& batches) {
			std::sort(entries.begin(), entries.end());
			for (size_t i = 0; i < entries.size(); i++) {
				if (i == 0 || entries[i].first != entries[i - 1].first)
					batches.push_back({ entries[i].second, 0, static_cast<uint32_t>(lists.Indices.size()), coarse(entries[i].first) });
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
			return { d.Skinned, d.Mesh->Key, UseShadowLod(d.Mesh->CoarseCell, ModelScale(d.Model), texel) };
		}
	}

	void BuildDrawLists(DrawLists& lists, const SceneFrameData& data, const SunShadowFit* sun, const LocalShadowLayout& layout, const LocalShadowWork& work) {
		lists.Clear();
		lists.Instances.reserve(data.Draws.size() + data.Transparent.size() + data.Casters.size());

		const uint32_t opaque = AddInstances(data.Draws, lists);
		std::vector<std::pair<MaterialKey, uint32_t>> draws;
		draws.reserve(data.Draws.size());
		for (uint32_t i = 0; i < data.Draws.size(); i++) {
			const DrawItem& d = data.Draws[i];
			draws.push_back({ { d.Pipeline, d.Skinned, d.Textures, d.Material, d.ParamsOffset, d.Mesh->Key }, i });
		}
		Batch(draws, opaque, [](const MaterialKey&) { return false; }, lists, lists.Opaque);

		// Blended: back to front as sorted, one call each
		const uint32_t transparent = AddInstances(data.Transparent, lists);
		for (uint32_t i = 0; i < data.Transparent.size(); i++) {
			lists.Transparent.push_back({ i, 1, static_cast<uint32_t>(lists.Indices.size()), false });
			lists.Indices.push_back(transparent + i);
		}

		const uint32_t casters = AddInstances(data.Casters, lists);
		const auto coarse = [](const CasterKey& key) { return std::get<2>(key); };
		std::vector<std::pair<CasterKey, uint32_t>> entries;
		entries.reserve(data.Casters.size());
		if (sun) {
			for (int c = 0; c < sun->Count; c++) {
				entries.clear();
				for (uint32_t i = 0; i < data.Casters.size(); i++) {
					const DrawItem& d = data.Casters[i];
					if (sun->Touches(c, d.BoundsCenter, d.BoundsRadius)) entries.push_back({ KeyOfCaster(d, sun->Texel[c]), i });
				}
				Batch(entries, casters, coarse, lists, lists.Sun[c]);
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
				Batch(entries, casters, coarse, lists, out[t]);
			}
		};
		tiles(work.Static, lists.StaticTiles);
		tiles(work.Moving, lists.MovingTiles);
	}

}
