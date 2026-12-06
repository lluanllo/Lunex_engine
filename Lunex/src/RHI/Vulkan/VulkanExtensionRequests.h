#pragma once

/**
 * @file VulkanExtensionRequests.h
 * @brief Extensions that optional modules (DLSS) need from the instance and the device. They
 * are added before VulkanContext::Init; the context enables the ones the system has and the
 * module checks VulkanContext::IsDeviceExtensionEnabled before it relies on them.
 */

#include <vulkan/vulkan.h>

#include <functional>
#include <string>
#include <vector>

namespace Lunex::RHI::Vk {

	struct VulkanExtensionRequest {
		std::string Module;   // who asks, for the log
		std::function<std::vector<std::string>()> Instance;
		std::function<std::vector<std::string>(VkInstance, VkPhysicalDevice)> Device;
	};

	class VulkanExtensionRequests {
	public:
		static void Add(VulkanExtensionRequest request);
		static const std::vector<VulkanExtensionRequest>& All();
	};

}
