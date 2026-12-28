#include "stpch.h"
#include "LocalShadowCache.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuMeshCache.h"
#include "Renderer/Quality.h"
#include "Renderer/RenderOptions.h"

namespace Lunex::VulkanScene {

	namespace {
		using H = ShadowTileCache;

		// What a caster puts into a depth map: its triangles and where they are. 0 = it changes every
		// frame (bones, vertices rewritten on the CPU)
		uint64_t CasterSignature(const DrawItem& d) {
			if (d.Crowd >= 0 || (d.Skinned && !d.PoseVersion) || !d.Mesh || d.Mesh->IndexVersion != 0) return 0;
			uint64_t h = H::Mix(H::kSeed, d.Mesh->Key);
			h = H::Mix(h, reinterpret_cast<uint64_t>(d.Mesh->Vertices.Handle));
			h = H::Mix(h, d.Mesh->IndexCount);
			h = H::Mix(h, d.PoseVersion);
			h = H::MixBytes(h, &d.Model, sizeof(glm::mat4));
			if (d.CutLocal) h = H::Mix(H::Mix(h, reinterpret_cast<uint64_t>(d.CutLocal)), d.CutVersion);
			return h | 1;
		}
	}

	LocalShadowWork LocalShadowCache::Plan(const LocalShadowLayout& layout, const std::vector<DrawItem>& casters) {
		std::vector<ShadowCasterKey> keys(casters.size());
		for (size_t i = 0; i < casters.size(); i++) {
			const DrawItem& d = casters[i];
			keys[i] = { d.BoundsCenter, d.BoundsRadius, d.Entity,
				H::Mix(H::Mix(H::kSeed, static_cast<uint64_t>(static_cast<uint32_t>(d.Entity))), reinterpret_cast<uint64_t>(d.Mesh)), CasterSignature(d) };
		}
		std::vector<ShadowTileKey> tiles(layout.Tiles.size());
		for (size_t t = 0; t < tiles.size(); t++) {
			const LocalShadowLayout::Owner& o = layout.Owners[t];
			// (what chooses the detail turned off or on: the tiles are drawn again)
			const RenderOptions& options = RenderOptions::Get();
			const uint64_t size = H::Mix(H::Mix(H::kSeed, layout.TileSize), (Quality::Get().Detail > 0.0f ? 1u : 0u) | (options.VirtualGeometry ? 2u : 0u) | (options.VoxelFoliage ? 4u : 0u));
			const float errors[2] = { options.ShadowError, options.FoliageShadowError };
			const uint64_t place = H::MixBytes(H::MixBytes(size, errors, sizeof(errors)), &layout.Tiles[t].Rect, sizeof(glm::vec4));
			tiles[t] = { layout.Tiles[t].VP, o.LightPos, o.Range, o.Entity, o.Visible, place };
		}
		return m_Tiles.Plan(tiles, keys);
	}

}
