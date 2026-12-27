#pragma once

/**
 * @file WaterRenderer.h
 * @brief Draws the water of a scene (Renderer/Water/WaterSurface.h) over the lit opaque image: it is written into the
 * depth and the entities, so that everything drawn later (clouds, fog, smoke, glass, particles) respects it.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "RHI/Vulkan/VulkanTexture.h"

namespace Lunex::VulkanScene {

	struct PassContext;
	struct SceneFrameData;

	class WaterRenderer {
	public:
		// Outside of a render pass; leaves the depth as an attachment. traced: the tracer has the scene of this frame, its
		// rays give the reflections (else they are looked for in the image)
		void Draw(PassContext& pc, const SceneFrameData& data, bool traced);

	private:
		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);

		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		VkPipeline m_Surface = VK_NULL_HANDLE;
		VkPipeline m_Inside = VK_NULL_HANDLE;   // over the whole view, when the eye is in the water
		VkPipeline m_Reflector = VK_NULL_HANDLE;   // the normals that its reflections are traced from
		Ref<VulkanTexture2D> m_Normals, m_Depth;   // what it draws, of the size of the traced reflections
		bool m_Failed = false;
	};

}
