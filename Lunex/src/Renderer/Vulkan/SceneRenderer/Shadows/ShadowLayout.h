#pragma once

/**
 * @file ShadowLayout.h
 * @brief Where the shadow maps look. The sun: an orthographic box around the first meters of
 * the view, snapped to whole texels. Point / spot lights: tiles of the local shadow atlas,
 * nearest lights first (a spot light takes one tile, a point light six cube faces).
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

#include <vector>

namespace Lunex {
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	struct SunShadowFit {
		glm::mat4 LightViewProj{ 1.0f };
		float WorldTexel = 0.0f;   // size of a shadow texel in world units
	};

	SunShadowFit FitSunShadow(const VulkanRenderView& view, const glm::mat4& viewProj, const glm::vec3& sunDirection);

	struct LocalShadowLayout {
		struct Owner { glm::vec3 LightPos; float Range; int Entity; };
		std::vector<GPULocalShadow> Tiles;   // matrices + atlas rectangles
		std::vector<Owner> Owners;           // per tile: the light (casters out of range are skipped)
		uint32_t TileSize = 1024;
	};

	// Writes each light's first tile into its Cone.z; lights that do not fit keep -1
	LocalShadowLayout LayoutLocalShadows(std::vector<GPULight>& lights, std::vector<LocalShadowCandidate>& candidates);

}
