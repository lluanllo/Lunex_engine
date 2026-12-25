#pragma once

/**
 * @file GpuParticles.h
 * @brief Particle emitters that live on the GPU (ParticleSystemComponent, Simulation = GPU): compute steps give birth
 * to the particles, move them and make them collide with what the view shows; each view then keeps those on screen,
 * lights them, sorts them by distance and draws them with one indirect draw per emitter.
 *
 * An emitter moves once per frame, in the first view that draws it (its depth is the one it collides with).
 * Shaders: raster/particles.
 */

#include "Renderer/Particles/ParticleRing.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <unordered_map>
#include <vector>

namespace Lunex::VulkanScene {

	struct PassContext;

	class GpuParticles {
	public:
		// One step of the emitters that have one to do, and what this view draws of each (outside a render pass; the
		// depth readable by the shaders). False: nothing to draw
		bool Update(PassContext& pc, const std::vector<ParticleEmitter>& emitters);
		// The sprites Update left ready, the farthest emitter first (inside a render pass: HDR, entities, depth read-only)
		void Draw(PassContext& pc);

		// Particles alive a frame or two ago (0: no such emitter)
		uint32_t GetAlive(uint64_t id) const;

	private:
		struct Emitter {
			ParticleRing Ring;
			Buffer Particles, Order, Work, Keys, Light;
			Buffer AliveReadback[kFramesInFlight];
			bool AlivePending[kFramesInFlight] = {};
			glm::mat4 World{ 1.0f };        // at the last step
			uint32_t Epoch = 0, Allocated = 0, Alive = 0;
			float Time = 0.0f;
			uint64_t LastStep = ~0ull, LastSeen = 0;   // frames
		};
		// An emitter in this view
		struct Active { const ParticleEmitter* Source; Emitter* State; VkDescriptorSet Set; bool Steps; };
		enum Step { Simulate, Arrange, Prefix, Scatter, kSteps };
		enum Look { Unlit, Lit, Additive, kLooks };

		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);
		void EnsureBuffers(Emitter& e, uint32_t capacity);
		void Release(Emitter& e);
		VkDescriptorSet MakeSet(PassContext& pc, const Emitter& e, VulkanTexture2D* sprite) const;

		std::unordered_map<uint64_t, Emitter> m_Emitters;
		std::vector<Active> m_Active;       // of the view being drawn
		std::vector<GPUEmitter> m_Upload;
		Ref<VulkanTexture2D> m_Noise;
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Steps[kSteps] = {}, m_Looks[kLooks] = {};
		bool m_Failed = false;
	};

}
