#pragma once

/**
 * @file LocalShadowCache.h
 * @brief What the local shadow atlas needs this frame. Point and spot light tiles live in two atlases:
 * a static one with the casters that keep still, kept from frame to frame, and the live one the
 * lighting reads: the static tile copied, then the moving casters drawn over it. A static tile is
 * drawn again only when its light, its place in the atlas or one of its still casters changes; a
 * light over still geometry costs one small copy (none while nothing moves near it).
 * Each tile draws only the casters inside its own frustum (a cube face sees a sixth of the light's
 * reach). Moving casters: skinned, rewritten every frame, or moved in the last few frames.
 */

#include "Renderer/Vulkan/SceneRenderer/Shadows/ShadowLayout.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Lunex::VulkanScene {

	struct LocalShadowWork {
		struct Tile {
			uint32_t Index = 0;              // tile of the layout (same place in both atlases)
			std::vector<uint32_t> Casters;   // indices into the frame's casters
		};
		std::vector<Tile> Static;            // static tiles to draw again, with their still casters
		std::vector<uint32_t> Copies;        // tiles copied from the static atlas into the live one (after Static)
		std::vector<Tile> Moving;            // live tiles that get their moving casters (after Copies)
	};

	class LocalShadowCache {
	public:
		// Plans the frame and assumes the plan is drawn (the atlases hold its result next frame)
		LocalShadowWork Plan(const LocalShadowLayout& layout, const std::vector<DrawItem>& casters);
		// The atlases lost their contents (created again, not drawn): every tile is drawn
		void Invalidate();

	private:
		struct History { uint64_t Signature = 0; uint32_t Still = 0; uint64_t Seen = 0; };

		// Whether each caster moves, updating how long each has kept still
		std::vector<uint64_t> Classify(const std::vector<DrawItem>& casters);

		std::vector<uint64_t> m_Static;   // per tile: what the static atlas holds (0 = nothing valid)
		std::vector<uint64_t> m_Live;     // per tile: the static tile copied alone (0 = something else)
		uint32_t m_TileSize = 0;
		std::unordered_map<uint64_t, History> m_History;   // per caster (entity and mesh)
		uint64_t m_Plans = 0;
	};

}
