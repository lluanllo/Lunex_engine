#pragma once

/**
 * @file GpuParticles.h
 * @brief Particle emitters that live on the GPU (ParticleSystemComponent, Simulation = GPU): compute steps give birth
 * to the particles, move them and make them collide with the scene (with every surface when there are rays this frame, else with what the view shows); each view then keeps those on screen,
 * lights them, sorts them by distance and draws them with one indirect draw per emitter (two with trails). Those that are
 * models are instances of the mesh passes (PlaceMeshes), with their materials, shadows and motion.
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
		bool Update(PassContext& pc, const std::vector<ParticleEmitter>& emitters, const ForceFields& forces);
		// The sprites Update left ready, the farthest emitter first (inside a render pass: HDR, entities, depth read-only)
		void Draw(PassContext& pc);

		// The shadow of those that cast one as the last frame left them, seen from the sun (inside a render pass over the map of
		// Volumes/SmokeShadowMap)
		void DrawShadow(PassContext& pc, const std::vector<ParticleEmitter>& emitters);

		// The models of the particles into the instances kept for them (SceneFrameData::Crowds), as the last frame left them:
		// before the first pass that draws meshes, outside a render pass
		void PlaceMeshes(PassContext& pc, const SceneFrameData& data, uint32_t firstInstance);

		// Some particles spread over those alive (ParticleEmitter::Lights of them at most), where they are now more or less:
		// read a frame or two ago and moved on
		struct Seen { glm::vec3 Position, Velocity; float Age, Life, Size; glm::vec4 Tint; };
		std::vector<Seen> GetSeen(uint64_t id) const;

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
			struct Sample { Buffer Read; uint32_t Count = 0; float Time = 0.0f; } Samples[kFramesInFlight];
			std::vector<Seen> Seen;
			float SeenTime = 0.0f;          // of the emitter when they were like that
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
		VkDescriptorSet MakeSet(PassContext& pc, const Emitter& e, const ParticleEmitter& source, VkBuffer emitters) const;
		// Rays against the scene, when this frame has traced any (light probes, path traced view): their set, or null
		VkDescriptorSet MakeTracedSet();
		void ReadSample(Emitter& e, uint32_t slot);
		// Copies a few of the living particles for the CPU (outside a render pass)
		void TakeSample(VkCommandBuffer cmd, Emitter& e, uint32_t slot, uint32_t count);

		std::unordered_map<uint64_t, Emitter> m_Emitters;
		std::vector<Active> m_Active;       // of the view being drawn
		std::vector<GPUEmitter> m_Upload;
		Ref<VulkanTexture2D> m_Noise;
		std::unique_ptr<Image3D> m_NoGas;   // for the emitters outside any
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Steps[kSteps] = {}, m_Looks[kLooks] = {}, m_Trails[kLooks] = {}, m_Shadow = VK_NULL_HANDLE;
		// The step that places the models: writes the instances and last frame's matrices
		VkDescriptorSetLayout m_PlaceSetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_PlaceLayout = VK_NULL_HANDLE;
		VkPipeline m_Place = VK_NULL_HANDLE;
		// The simulation that collides with every surface
		VkDescriptorSetLayout m_TracedSetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_TracedLayout = VK_NULL_HANDLE;
		VkPipeline m_TracedStep = VK_NULL_HANDLE;
		VkDescriptorPool m_TracedPool = VK_NULL_HANDLE;
		VkDescriptorSet m_TracedSets[kFramesInFlight] = {};
		uint64_t m_TracedFrame = ~0ull;     // the last set was written in
		bool m_Failed = false;
	};

}
