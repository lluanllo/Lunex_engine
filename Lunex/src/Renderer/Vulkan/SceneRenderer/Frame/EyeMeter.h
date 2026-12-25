#pragma once

/**
 * @file EyeMeter.h
 * @brief Eye adaptation of the views: counts the HDR image of each one into a histogram on the GPU, reads it back
 * when its frame slot comes back (a frame or two late) and gives it to Renderer/PostProcess/EyeAdaptation.h.
 */

#include "Renderer/PostProcess/EyeAdaptation.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"

#include <chrono>

namespace Lunex::VulkanScene {

	struct ViewTargets;
	struct FrameResources;

	// The eye of one view
	struct ViewEye {
		EyeAdaptation Eye;
		Buffer Bins;                       // on the GPU
		const void* Scene = nullptr;       // what it was looking at: another one is seen adapted
		std::chrono::steady_clock::time_point Last{};
	};

	class EyeMeter {
	public:
		// Reads the histogram of the previous use of this slot and moves the eye; what multiplies the exposure this
		// frame (1 when `on` is false)
		static float Look(ViewTargets& view, FrameResources& frame, const void* scene, bool on);
		// Counts view.HDR for a later Look (outside a render pass; leaves it readable by the shaders)
		void Count(VkCommandBuffer cmd, ViewTargets& view, FrameResources& frame);

	private:
		bool EnsurePipeline();

		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Pipeline = VK_NULL_HANDLE;
		bool m_Failed = false;
	};

}
