#pragma once

/**
 * @file GpuTimer.h
 * @brief GPU time of a view: two timestamps around its commands, read when the same view slot
 * comes back (its fence was waited by then).
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

namespace Lunex::VulkanScene {

	struct SceneResources;
	struct FrameResources;

	class GpuTimer {
	public:
		GpuTimer(SceneResources& resources, FrameResources& frame, uint32_t viewID);

		// Milliseconds of the previous use of this slot (-1 = none)
		float ReadPrevious();
		void Begin(VkCommandBuffer cmd);
		void End(VkCommandBuffer cmd);

	private:
		SceneResources& m_Resources;
		FrameResources& m_Frame;
		uint32_t m_FirstQuery = 0;
	};

}
