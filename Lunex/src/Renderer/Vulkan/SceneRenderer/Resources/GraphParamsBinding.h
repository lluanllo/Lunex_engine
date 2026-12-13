#pragma once

/**
 * @file GraphParamsBinding.h
 * @brief The GraphParams (set 2) of a node graph drawn outside the scene's frame (node previews,
 * the baked sky): one host buffer and descriptor set per frame slot, filled before each draw.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"

#include <glm/glm.hpp>

#include <vector>

namespace Lunex::VulkanScene {

	struct SceneResources;

	class GraphParamsBinding {
	public:
		// Writes `params` into this frame slot's buffer; the set to bind at set 2 (dynamic offset 0), null if it cannot be made
		VkDescriptorSet Upload(SceneResources& resources, const std::vector<glm::vec4>& params);
		// Freed once the frames in flight are done with them
		void Release();

	private:
		static VkDescriptorPool Pool();

		Buffer m_Params[kFramesInFlight];
		VkDescriptorSet m_Sets[kFramesInFlight] = {};
	};

}
