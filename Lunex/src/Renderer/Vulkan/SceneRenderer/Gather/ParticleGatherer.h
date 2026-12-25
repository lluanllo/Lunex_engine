#pragma once

/**
 * @file ParticleGatherer.h
 * @brief The emitters whose particles live on the GPU (ParticleSystemComponent::UsesGpu) for a view, the farthest
 * first, at most kMaxEmitters. The first view of a frame takes the time and the births they have waiting.
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

namespace Lunex {
	class Scene;
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	class GpuParticles;

	void GatherParticles(Scene& scene, const VulkanRenderView& view, const GpuParticles& particles, SceneFrameData& data);

}
