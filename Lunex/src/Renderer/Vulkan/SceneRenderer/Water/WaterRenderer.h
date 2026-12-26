#pragma once

/**
 * @file WaterRenderer.h
 * @brief Draws the water of a scene (Renderer/Water/WaterSurface.h) over the lit opaque image: it is written into the
 * depth and the entities, so that everything drawn later (clouds, fog, smoke, glass, particles) respects it.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

namespace Lunex::VulkanScene {

	struct PassContext;
	struct SceneFrameData;

	class WaterRenderer {
	public:
		// Outside of a render pass; leaves the depth as an attachment
		void Draw(PassContext& pc, const SceneFrameData& data);

	private:
		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);

		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Surface = VK_NULL_HANDLE;
		VkPipeline m_Inside = VK_NULL_HANDLE;   // over the whole view, when the eye is in the water
		bool m_Failed = false;
	};

}
