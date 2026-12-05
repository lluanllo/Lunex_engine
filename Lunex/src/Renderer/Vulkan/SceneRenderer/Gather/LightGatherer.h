#pragma once

/**
 * @file LightGatherer.h
 * @brief The lights of a view: light components (and which one is the shadowed sun), then
 * emissive meshes as box lights; the shadow-casting ones become local shadow candidates.
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

namespace Lunex {
	class Scene;
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	// `pathTrace`: also fills what the path tracer needs (shadow flags, bulb radius, emission per entity)
	void GatherLights(Scene& scene, const VulkanRenderView& view, bool pathTrace, float emissiveLightIntensity, SceneFrameData& data);

}
