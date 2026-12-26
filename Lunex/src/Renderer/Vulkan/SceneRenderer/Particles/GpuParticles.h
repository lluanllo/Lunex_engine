#pragma once

/**
 * @file GpuParticles.h
 * @brief Particle emitters that live on the GPU (ParticleSystemComponent, Simulation = GPU): compute steps give birth
 * to the particles, move them and make them collide with what the view shows; each view then keeps those on screen,
 * lights them, sorts them by distance and draws them with one indirect draw per emitter (two with trails).
 *
 * An emitter moves once per frame, in the first view that draws it (its depth is the one it collides with).
 * Shaders: raster/particles.
 */

#include "Renderer/Particles/ParticleProgram.h"
#include "Renderer/Particles/ParticleRing.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/Image3D.h"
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

		// The slots that can hold a living particle, from First on and going on at 0 after the last one
		struct Living { VkBuffer Particles = VK_NULL_HANDLE; uint32_t First = 0, Count = 0, Capacity = 0; float Seconds = 0.0f; };
		Living GetLiving(uint64_t id) const;

		// Particles alive a frame or two ago (0: no such emitter)
		uint32_t GetAlive(uint64_t id) const;

	private:
		struct Emitter {
			ParticleRing Ring;
			Buffer Particles, Order, Work, Keys, Light, Program, Trails;
			std::shared_ptr<const ParticleProgram> Made;   // what Program holds
			VkDeviceSize TrailBytes = 0;
			int TrailPoints = 0;            // of each particle (0: no trail)
			uint32_t TrailHead = 0;         // newest point of the rings
			float TrailTime = 0.0f;         // since it moved on
			Buffer AliveReadback[kFramesInFlight];
			bool AlivePending[kFramesInFlight] = {};
			glm::mat4 World{ 1.0f };        // at the last step
			uint32_t Epoch = 0, Allocated = 0, Alive = 0;
			float Time = 0.0f;
			uint32_t FirstLiving = 0;
			float StepSeconds = 0.0f;       // of the last step
			uint64_t LastStep = ~0ull, LastSeen = 0;   // frames
		};
		// An emitter in this view
		struct Active { const ParticleEmitter* Source; Emitter* State; VkDescriptorSet Set; bool Steps; };
		enum Step { Simulate, Arrange, Prefix, Scatter, kSteps };
		enum Look { Unlit, Lit, Additive, kLooks };

		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);
		void EnsureBuffers(Emitter& e, uint32_t capacity);
		void Release(Emitter& e);
		// The table of an emitter made with nodes, in device memory; copied when it is another one (outside a render pass)
		void UploadProgram(VkCommandBuffer cmd, Emitter& e, const std::shared_ptr<const ParticleProgram>& program);
		void EnsureTrails(Emitter& e, uint32_t capacity, int points);
		VkDescriptorSet MakeSet(PassContext& pc, const Emitter& e, const ParticleEmitter& source) const;

		std::unordered_map<uint64_t, Emitter> m_Emitters;
		std::vector<Active> m_Active;       // of the view being drawn
		std::vector<GPUEmitter> m_Upload;
		Ref<VulkanTexture2D> m_Noise;
		std::unique_ptr<Image3D> m_NoGas;   // for the emitters outside any
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Steps[kSteps] = {}, m_Looks[kLooks] = {}, m_Trails[kLooks] = {};
		bool m_Failed = false;
	};

}
