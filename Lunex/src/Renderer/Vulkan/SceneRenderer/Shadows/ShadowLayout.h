#pragma once

/**
 * @file ShadowLayout.h
 * @brief Where the shadow maps look. The sun: cascades, orthographic boxes around slices of the
 * view (near ones small and sharp, far ones large), each a tile of the sun's atlas, snapped to
 * whole texels. Point / spot lights: tiles of the local shadow atlas,
 * nearest lights first (a spot light takes one tile, a point light six cube faces); lights that
 * light nothing in view get none.
 */

#include "Renderer/Shadows/ShadowReach.h"
#include "Renderer/Shadows/ShadowTypes.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

#include <vector>

namespace Lunex {
	struct VulkanRenderView;
	struct ViewFrustum;
}

namespace Lunex::VulkanScene {

	struct SunShadowFit {
		int Count = 0;                               // cascades in use (orthographic views: one)
		uint32_t CascadeSize = 2048;                 // texels of the side of each
		glm::mat4 ViewProj[kSunCascades]{};          // light clip space of each cascade (its whole tile)
		glm::mat4 View[kSunCascades]{};              // light view of each (caster culling)
		float Radius[kSunCascades]{};                // half size of each box (world)
		glm::vec4 Far{ 0.0f };                       // view depth where each cascade ends
		glm::vec4 Texel{ 0.0f };                     // world size of a texel of each
		glm::vec4 Depth{ 0.0f };                     // world depth of each box (shadow map 0..1)
		glm::vec4 Reach[kSunCascades][kMostReachPlanes]{};   // where what throws a shadow into what is seen of each one is
		int ReachPlanes[kSunCascades]{};             // 0: anywhere in its box

		// Whether a bounding sphere can throw a shadow into cascade i. `sure`: what it bounds is inside it (not one of another pose)
		bool Touches(int i, const glm::vec3& center, float radius, bool sure = true) const;
	};

	// `shadows`: as they are drawn (Quality::Shadows)
	SunShadowFit FitSunShadow(const VulkanRenderView& view, const glm::mat4& viewProj, const glm::vec3& sunDirection, const ShadowConfig& shadows);

	struct LocalShadowLayout {
		// Visible: the tile's frustum reaches into the view (else nothing it shadows is seen)
		// TexelSlope: world size of a texel of the tile per unit of distance from the light
		struct Owner { glm::vec3 LightPos; float Range; int Entity; bool Visible = true; float TexelSlope = 0.0f; };
		std::vector<GPULocalShadow> Tiles;   // matrices + atlas rectangles
		std::vector<Owner> Owners;           // per tile: the light (casters out of range are skipped)
		uint32_t AtlasSize = kLocalShadowSize;
		uint32_t TileSize = 1024;
	};

	// Writes each light's first tile into its Cone.z; lights that do not fit or are out of `view` keep -1
	LocalShadowLayout LayoutLocalShadows(std::vector<GPULight>& lights, std::vector<LocalShadowCandidate>& candidates, const ViewFrustum& view, const ShadowConfig& shadows);

}
