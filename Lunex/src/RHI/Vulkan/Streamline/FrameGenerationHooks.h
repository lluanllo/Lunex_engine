#pragma once

/**
 * @file FrameGenerationHooks.h
 * @brief What VulkanContext does for DLSS Frame Generation (FrameGeneration.h): load Streamline
 * before the instance, give it the extensions, features and queues it asks for, and call the
 * swapchain, the present and the surface through its proxies.
 */

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex::RHI::Vk {

	class FrameGenerationHooks {
	public:
		// Loads Streamline when the game requested it (verifies the signature of sl.interposer.dll
		// first). False = runs without it
		static bool Load();
		static bool IsLoaded();
		static std::vector<std::string> InstanceExtensions();
		struct DeviceNeeds {
			std::vector<std::string> Extensions;
			std::vector<const char*> Features12, Features13;
			uint32_t GraphicsQueues = 0, ComputeQueues = 0, OpticalFlowQueues = 0;
			bool VSyncOff = false;
		};
		static DeviceNeeds DeviceRequirements();
		// Turns on in v12 / v13 the features it needs that the GPU has
		static void EnableFeatures(const DeviceNeeds& needs, VkPhysicalDeviceVulkan12Features& v12, VkPhysicalDeviceVulkan13Features& v13,
			const VkPhysicalDeviceVulkan12Features& supported12, const VkPhysicalDeviceVulkan13Features& supported13);
		struct DeviceInfo {
			VkInstance Instance = VK_NULL_HANDLE;
			VkPhysicalDevice PhysicalDevice = VK_NULL_HANDLE;
			VkDevice Device = VK_NULL_HANDLE;
			uint32_t GraphicsFamily = 0, GraphicsIndex = 0;   // where Streamline's queues start
			uint32_t ComputeFamily = 0, ComputeIndex = 0;
			uint32_t OpticalFlowFamily = 0, OpticalFlowIndex = 0;
			bool NativeOpticalFlow = false;
		};
		// After the device: tells Streamline and checks that DLSS-G runs on it
		static bool AttachDevice(const DeviceInfo& info);
		// The calls Streamline intercepts (null members = call Vulkan directly)
		struct Proxies {
			PFN_vkCreateSwapchainKHR CreateSwapchain = nullptr;
			PFN_vkDestroySwapchainKHR DestroySwapchain = nullptr;
			PFN_vkGetSwapchainImagesKHR GetSwapchainImages = nullptr;
			PFN_vkAcquireNextImageKHR AcquireNextImage = nullptr;
			PFN_vkQueuePresentKHR QueuePresent = nullptr;
			PFN_vkDeviceWaitIdle DeviceWaitIdle = nullptr;
			PFN_vkDestroySurfaceKHR DestroySurface = nullptr;
		};
		static const Proxies& GetProxies();
		// Streamline's version of an instance call (null when it is not loaded): the surface is
		// made through it before the device exists
		static PFN_vkVoidFunction InstanceProc(VkInstance instance, const char* name);
		// Start of a frame: a new frame token, Reflex sleeps here, simulation starts
		static void BeginFrame();
		static void OnSwapchainRecreated();
		static void Shutdown();   // before the device is destroyed
	};

}
