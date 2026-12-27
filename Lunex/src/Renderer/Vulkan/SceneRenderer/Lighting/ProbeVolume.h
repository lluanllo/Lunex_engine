#pragma once

/**
 * @file ProbeVolume.h
 * @brief Global illumination of raster views: a grid of light probes around the camera that the
 * path tracer lights (VulkanPathTracer::TraceRasterLight, full paths: bounces, the sky through
 * openings, emitters seen through other surfaces) and the lighting reads (raster/lib/probes.glsl).
 *
 * Three nested grids (cascades), each with twice the spacing of the one inside it: the finest lights what is
 * near the camera, the coarser ones what is farther (a courtyard below, the other end of a hall) instead of
 * the open sky. Every grid moves with the camera a cell at a time; its slots are toroidal (a cell keeps the slot
 * mod(cell, grid)), so moving only refreshes the probes that came in. Each frame a batch of
 * probes is traced: the slots that hold the wrong cell first (nearest the camera first), then
 * half of what is left for the probes in front of the camera (they light what is seen), a quarter for
 * those that were traced few times (nearest first: their light is still noise), the rest for all of them in turn. gi/probe_update.comp blends the rays into each probe's tiles of three atlases
 * (irradiance, reflected light + sky share, distances) and records which cell the slot holds.
 * Sampling ignores slots that hold another cell, were never updated or sit inside an object.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <glm/glm.hpp>

#include <vector>

namespace Lunex {
	struct ProbeTraceRequest;
}

namespace Lunex::VulkanScene {

	struct FrameUBO;

	struct ProbeSettings {
		float Spacing = 1.0f;       // world units between probes
		uint32_t Rays = 128;        // per probe and update
		uint32_t Budget = 512;      // probes updated per frame
		uint32_t Bounces = 3;       // of each ray's path
		float Hysteresis = 0.97f;   // share of the old light kept by each update (after the first ones)
	};

	class ProbeVolume {
	public:
		static constexpr int kGridX = 32, kGridY = 16, kGridZ = 32;   // probes per axis of each cascade
		static constexpr int kCascades = kProbeCascades;              // spacing x1, x2, x4
		static constexpr int kAtlasColumns = 128;                     // tiles per atlas row

		// Everything the probes hold is of another place: they start again
		void Forget() { m_SlotCell.clear(); }

		// Centres the grid on the camera and picks this frame's batch; fills the frame constants
		// (left off until the probes were updated once)
		void Place(const glm::vec3& camera, const glm::vec3& forward, const ProbeSettings& settings, FrameUBO& ubo);
		// Outside rendering, around the trace of the batch (Lighting/TracedLight): the points the
		// slots' probes moved to (empty: nothing to trace); then the rays blended into the atlases
		// (when traced: else the probes keep their light) and the atlases left readable
		ProbeTraceRequest BeginTrace(VkCommandBuffer cmd);
		void EndTrace(VkCommandBuffer cmd, bool traced);

		// For set 0 of the scene passes (null until created)
		VulkanTexture2D* GetIrradiance() const { return m_Irradiance.get(); }
		VulkanTexture2D* GetDistance() const { return m_Distance.get(); }
		VulkanTexture2D* GetRadiance() const { return m_Radiance.get(); }
		VkBuffer GetStates() const { return m_States.Handle; }
		bool IsReady() const { return m_Updated; }

	private:
		bool EnsureResources();
		void PickBatch(const glm::vec3& camera, const glm::vec3& forward);
		glm::ivec3 CellOfSlot(int slot) const;   // in the slot's cascade
		float SpacingOf(int slot) const;
		VkDescriptorSet WriteSet(uint32_t frame);

		ProbeSettings m_Settings;
		glm::ivec3 m_First[kCascades]{};         // first cell of each cascade's grid
		std::vector<glm::ivec3> m_SlotCell;      // cell each slot was last traced for
		std::vector<uint8_t> m_Updates;          // times each slot was traced for its cell (up to kSettled)
		std::vector<int> m_Batch;                // slots traced this frame
		uint32_t m_Cursor = 0;                   // round-robin position over every slot
		uint32_t m_NearCursor = 0;               // and over the box in front of the camera
		uint64_t m_Frame = 0;
		bool m_Updated = false;
		bool m_Failed = false;
		bool m_StatesCleared = false;

		Ref<VulkanTexture2D> m_Irradiance, m_Distance, m_Radiance;
		Buffer m_States, m_Rays;
		Buffer m_Points[kFramesInFlight];        // host: rotation, counts, then the batch's points (w = slot)
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Pipeline = VK_NULL_HANDLE;
		VkDescriptorPool m_Pool = VK_NULL_HANDLE;
		VkDescriptorSet m_Sets[kFramesInFlight] = {};
		VkDescriptorSet m_TraceSet = VK_NULL_HANDLE;   // between BeginTrace and EndTrace
	};

}
