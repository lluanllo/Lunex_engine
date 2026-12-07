#pragma once

/**
 * @file ShadowLayout.h
 * @brief Where the shadow maps look. The sun: cascades, orthographic boxes around slices of the
 * view (near ones small and sharp, far ones large), each a tile of the sun's atlas, snapped to
 * whole texels. Point / spot lights: tiles of the local shadow atlas,
 * nearest lights first (a spot light takes one tile, a point light six cube faces).
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

#include <vector>

namespace Lunex {
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	struct SunShadowFit {
		int Count = 0;                               // cascades in use (orthographic views: one)
		glm::mat4 ViewProj[kSunCascades]{};          // light clip space of each cascade (its whole tile)
		glm::mat4 View[kSunCascades]{};              // light view of each (caster culling)
		float Radius[kSunCascades]{};                // half size of each box (world)
		glm::vec4 Far{ 0.0f };                       // view depth where each cascade ends
		glm::vec4 Texel{ 0.0f };                     // world size of a texel of each
		glm::vec4 Depth{ 0.0f };                     // world depth of each box (shadow map 0..1)

		// Whether a bounding sphere can throw a shadow into cascade i
		bool Touches(int i, const glm::vec3& center, float radius) const;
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
