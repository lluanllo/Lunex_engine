#pragma once

/**
 * @file LiquidSimulation.h
 * @brief Free liquids (a simulation graph with a Liquid) solved and drawn on the GPU: water, honey, lava. Drops carry the
 * liquid and its speed (APIC) and a grid makes it keep its volume; each view draws the drops as one smooth surface that
 * bends what is behind it. The box, its shapes, its solids and its fields are those of a gas domain.
 *
 * A liquid moves once per frame, in the first view that has it. Shaders: raster/liquid.
 */

#include "Renderer/Vulkan/SceneRenderer/Gas/DomainSolids.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/Image3D.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <memory>
#include <unordered_map>
#include <vector>

namespace Lunex::VulkanScene {

	struct PassContext;

	class LiquidSimulation {
	public:
		// Moves those that have time to do. False: nothing to draw
		bool Update(PassContext& pc, std::vector<GasDomain>& domains);
		// Over the HDR image, its entities and its depth (outside a render pass)
		void Draw(PassContext& pc);

		// Their shadow as the last frame left them, seen from the sun (inside a render pass over the map of Volumes/SmokeShadowMap)
		void DrawShadow(PassContext& pc, const std::vector<GasDomain>& domains);

		bool IsAwake(uint64_t id) const;
		glm::ivec2 GetDrops(uint64_t id) const;   // in use and at most, a few frames ago
		// What it did to the solids in it a few frames ago
		std::vector<LiquidPush> GetPushes(uint64_t id) const;

	private:
		enum Program { Solids, Kind, Speed, Thick, Divergence, Pressure, Project, Emit, Splat, Sweep, Move, Push, kPrograms };

		struct Pool {
			GasGrid Grid;
			uint32_t Most = 0;                               // drops
			Buffer Drops, Left, Speed, Other, Pressure, Cells, State, Free, Live, Pushes;
			std::unique_ptr<Image3D> Solid;
			DomainSolids Obstacles;
			Buffer Readback[kFramesInFlight];
			uint64_t ReadbackStep[kFramesInFlight] = {};     // the step it was asked after (0: not asked)
			std::vector<int> ReadbackSolids[kFramesInFlight];
			std::vector<LiquidPush> Pushed;
			uint64_t PushedFrame = 0, SeenFrame = 0;         // when that came, and the last one some view had it in sight
			uint32_t Epoch = 0, Alive = 0, Slots = 0;
			double Time = 0.0;
			uint64_t Steps = 0, LastFed = 0, LastFrame = ~0ull, LastSeen = 0;
			bool Fresh = true, Asleep = true, NoMemory = false;
		};
		struct Active { const GasDomain* Source; Pool* State; uint32_t Offset; VkDescriptorSet Set; };

		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);
		void BeginSets();   // empties the pool of the frame the first time
		bool Create(Pool& p, const GasGrid& grid, uint32_t most);
		void Release(Pool& p);
		void Clear(VkCommandBuffer cmd, Pool& p);
		void ReadBack(Pool& p, const GasDomain& domain, uint32_t slot);
		void Step(PassContext& pc, const Active& a, bool first);
		// As many groups as the slots in use, or the cells with liquid, ask for (kSlots, kWet in their place)
		void Run(PassContext& pc, const Active& a, Program program, const glm::ivec3& groups, const glm::ivec4& p = {}, const glm::ivec4& q = {});
		struct Images { const VulkanTexture2D* Distance = nullptr; const VulkanTexture2D* Thickness = nullptr; const VulkanTexture2D* Depth = nullptr; };
		VkDescriptorSet MakeSet(PassContext& pc, const Active& a, const Images& images);

		std::unordered_map<uint64_t, Pool> m_Pools;
		std::vector<Active> m_Active;
		VkDescriptorPool m_Sets[kFramesInFlight] = {};
		uint64_t m_SetsFrame = ~0ull;
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Programs[kPrograms] = {}, m_Drops = VK_NULL_HANDLE, m_Thickness = VK_NULL_HANDLE, m_Smooth = VK_NULL_HANDLE, m_Surface = VK_NULL_HANDLE, m_Solid = VK_NULL_HANDLE,
			m_Shadow = VK_NULL_HANDLE, m_SolidShadow = VK_NULL_HANDLE;
		bool m_Failed = false;
	};

}
