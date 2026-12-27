#pragma once

/**
 * @file GasSimulation.h
 * @brief Fire, smoke and explosions (GasDomainComponent) solved and drawn on the GPU. The velocity lives on the faces of
 * the cells of a coarse grid and is made free of divergence with a multigrid solver; temperature, fuel and smoke are
 * carried by it in voxels of half the side, only where there is any (bricks of 8). Each view marches rays through them.
 *
 * A domain moves once per frame, in the first view that has it. One with nothing in it costs nothing.
 * Shaders: raster/gas.
 */

#include "Renderer/Vulkan/SceneRenderer/Gas/GasTypes.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/Image3D.h"

#include <atomic>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Lunex::VulkanScene {

	struct PassContext;

	class GasSimulation {
	public:
		// Moves the domains that have time to do and leaves them ready to be drawn (outside a render pass; the depth
		// readable by the shaders). False: nothing to draw
		bool Update(PassContext& pc, std::vector<GasDomain>& domains);
		// The domains Update left ready, the farthest first (inside a render pass over the HDR image)
		void Draw(PassContext& pc);

		// Their shadow as the last frame left them, seen from the sun (inside a render pass over the map of Volumes/SmokeShadowMap)
		void DrawShadow(PassContext& pc, const std::vector<GasDomain>& domains);

		// The same gas for the path tracer. Empty on a GPU without ray tracing
		TracedGas GetTraced(const std::vector<GasDomain>& domains);

		// Null when the domain has no fire
		const GasGlow* GetGlow(uint64_t id) const;
		// Of its gas now, on the lower faces of its cells (GENERAL layout). Null when it is empty
		const Image3D* GetVelocity(uint64_t id) const;
		// It has gas, or had some when it was last read back
		bool IsAwake(uint64_t id) const;
		// Voxels being simulated and those of its whole box, a few frames ago (inspector)
		glm::ivec2 GetVoxels(uint64_t id) const;

	private:
		static constexpr int kLevels = GasGrid::kLevels;
		enum Program { Bricks, Solids, Faces, Curl, Velocity, Splat, Source, Divergence, Pressure, Project, Advect, Glow, Light, kPrograms };

		struct VoxelJob {
			std::vector<GasSolidMesh> Meshes;
			std::vector<std::shared_ptr<const Model>> KeepAlive;
			glm::ivec3 Cells{ 0 };
			std::vector<uint32_t> Bits;
			std::atomic<bool> Done{ false };
			uint64_t Key = 0;
		};

		struct Volume {
			GasGrid Grid;
			std::unique_ptr<Image3D> Medium[3];              // [0] now, [1] the next one, [2] halfway
			std::unique_ptr<Image3D> Velocity[2], Curl, Solid, Pressure[kLevels], Right[kLevels], Faces[kLevels];
			std::unique_ptr<Image3D> Light, Sky, Glow[3];
			Buffer Bricks, SolidBits;
			Buffer Splats;                                   // of the particles, when a source has them
			uint64_t SolidKey = 0;                           // what SolidBits holds
			std::shared_ptr<VoxelJob> Job;
			std::unordered_map<int, glm::mat4> Placed;       // entity -> where it was at the last step
			Buffer Readback[kFramesInFlight];
			uint64_t ReadbackStep[kFramesInFlight] = {};     // the step it was asked after (0: not asked)
			uint32_t Epoch = 0;
			double Time = 0.0;                               // simulated up to here
			uint64_t Steps = 0, LastFed = 0;
			uint64_t LastFrame = ~0ull;                      // moved in
			uint64_t LastSeen = 0, Lit = 0;
			uint32_t Busy = 0;                               // bricks, when they were last read
			GasGlow Fire;
			bool Fresh = true, Asleep = true;
			bool NoMemory = false;                           // it did not fit: not tried again until it is another size
		};
		struct Active { const GasDomain* Source; Volume* State; uint32_t Offset; };
		// What a step reads and writes: images of tA.. and of the bindings 7 and 8
		struct Images { const Image3D* Read[5] = {}; const Image3D* Write[2] = {}; VkBuffer Particles = VK_NULL_HANDLE; };

		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);
		void BeginSets();   // empties the pool of the frame the first time
		bool Create(Volume& v, const GasGrid& grid);
		void Release(Volume& v);
		void Clear(VkCommandBuffer cmd, Volume& v);
		void ReadBack(Volume& v, uint32_t slot);
		// Its gas can be read as the last frame left it. Null: there is none
		Volume* Settled(const GasDomain& domain);
		void UpdateSolidVoxels(Volume& v, GasDomain& domain);
		// The particles of its sources, as they are now. False: nothing feeds it
		bool FindParticles(PassContext& pc, Volume& v, GasDomain& domain);
		void Moves(Volume& v, GasDomain& domain, float seconds);
		void Step(PassContext& pc, const Active& a, bool first);
		void LightUp(PassContext& pc, const Active& a, uint32_t slot);
		VkDescriptorSet MakeSet(PassContext& pc, const Active& a, const Images& images, bool depth = false);
		void Run(PassContext& pc, const Active& a, Program program, const Images& images, const glm::ivec3& groups, const glm::ivec4& p = {}, const glm::ivec4& q = {});

		std::unordered_map<uint64_t, Volume> m_Volumes;
		std::vector<Active> m_Active;
		VkDescriptorPool m_Pools[kFramesInFlight] = {};
		uint64_t m_PoolFrame = ~0ull;
		uint32_t m_SetsUsed = 0;                             // of the pool of this frame
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Programs[kPrograms] = {}, m_Draw = VK_NULL_HANDLE, m_Shadow = VK_NULL_HANDLE;
		bool m_Failed = false;
	};

}
