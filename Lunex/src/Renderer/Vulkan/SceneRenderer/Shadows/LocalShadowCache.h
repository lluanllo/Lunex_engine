#pragma once

/**
 * @file LocalShadowCache.h
 * @brief What the Vulkan local shadow atlases need this frame: the frame's casters and tiles handed
 * to the shared planner (Renderer/Shadows/ShadowTileCache) with two layers. Point and spot light
 * tiles live in a static atlas (casters that keep still, kept from frame to frame) and the live one
 * the lighting reads (the static tile copied, then the moving casters drawn over it).
 */

#include "Renderer/Shadows/ShadowTileCache.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/ShadowLayout.h"

#include <vector>

namespace Lunex::VulkanScene {

	using LocalShadowWork = ShadowTilePlan;   // tile indices: the layout's; caster indices: the frame's casters

	class LocalShadowCache {
	public:
		LocalShadowWork Plan(const LocalShadowLayout& layout, const std::vector<DrawItem>& casters);
		void Invalidate() { m_Tiles.Invalidate(); }

	private:
		ShadowTileCache m_Tiles{ true };
	};

}
