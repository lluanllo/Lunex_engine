#pragma once

/**
 * @file ParticleGatherer.h
 * @brief The emitters whose particles live on the GPU (ParticleSystemComponent::UsesGpu) for a view, the farthest
 * first, at most kMaxEmitters, and the light of the particles that give any. The first view of a frame takes the time and the births they have waiting.
 */

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

namespace Lunex {
	class Scene;
	struct ParticleSystemComponent;
	struct VulkanRenderView;
}

namespace Lunex::VulkanScene {

	class GpuParticles;

	// The light that some of the particles of each emitter give (LightIntensity), as lamps without shadows
	void GatherParticleLights(Scene& scene, const VulkanRenderView& view, const GpuParticles& particles, SceneFrameData& data);
	// How far from the emitter its particles can be, more or less
	float ParticleReach(const ParticleSystemComponent& ps, const glm::mat4& world);
	void GatherParticles(Scene& scene, const VulkanRenderView& view, const GpuParticles& particles, SceneFrameData& data);

}
