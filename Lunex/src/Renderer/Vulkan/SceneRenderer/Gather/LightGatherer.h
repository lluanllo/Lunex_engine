#pragma once

/**
 * @file LightGatherer.h
 * @brief The lights of a view: light components (and which one is the shadowed sun), then
 * emissive meshes as box lights; the shadow-casting ones become local shadow candidates (the
 * emissive ones: those that light the view most).
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Lighting/LightClusters.h"

namespace Lunex {
	class Scene;
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	struct EmissiveLightSettings {
		float Intensity = 1.0f;   // scale of their light
		int Shadows = 8;          // how many get shadow maps
	};

	// `pathTrace`: also fills what the path tracer needs (shadow flags, bulb radius, emission per entity)
	void GatherLights(Scene& scene, const VulkanRenderView& view, bool pathTrace, const EmissiveLightSettings& emissive, SceneFrameData& data);

	// How far each light reaches (for BuildLightClusters): directional ones everywhere, the rest their range
	std::vector<LightReach> LightReaches(const std::vector<GPULight>& lights);

}
