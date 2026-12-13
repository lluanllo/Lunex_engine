#pragma once

/**
 * @file RayTracingFunctions.h
 * @brief Entry points of the ray tracing extensions (acceleration structures, ray tracing
 * pipelines, indirect tracing, opacity micromaps), loaded from the device once, when the path
 * tracer starts.
 */

#include "RHI/Vulkan/VulkanContext.h"

namespace Lunex::PathTrace {

	struct RayTracingFunctions {
		PFN_vkCreateAccelerationStructureKHR CreateAS = nullptr;
		PFN_vkDestroyAccelerationStructureKHR DestroyAS = nullptr;
		PFN_vkGetAccelerationStructureBuildSizesKHR BuildSizes = nullptr;
		PFN_vkGetAccelerationStructureDeviceAddressKHR ASAddress = nullptr;
		PFN_vkCmdBuildAccelerationStructuresKHR CmdBuild = nullptr;
		PFN_vkCmdCopyAccelerationStructureKHR CmdCopyAS = nullptr;
		PFN_vkCmdWriteAccelerationStructuresPropertiesKHR CmdWriteProperties = nullptr;
		PFN_vkCreateRayTracingPipelinesKHR CreatePipelines = nullptr;
		PFN_vkGetRayTracingShaderGroupHandlesKHR GroupHandles = nullptr;
		PFN_vkCmdTraceRaysKHR CmdTrace = nullptr;
		PFN_vkCmdTraceRaysIndirectKHR CmdTraceIndirect = nullptr;          // optional
		PFN_vkCreateMicromapEXT CreateMicromap = nullptr;                  // optional (opacity micromaps)
		PFN_vkDestroyMicromapEXT DestroyMicromap = nullptr;
		PFN_vkCmdBuildMicromapsEXT CmdBuildMicromaps = nullptr;
		PFN_vkGetMicromapBuildSizesEXT MicromapSizes = nullptr;
		PFN_vkGetRayTracingShaderGroupStackSizeKHR StackSize = nullptr;    // optional

		// False when a required one is missing
		bool Load(VkDevice device);
	};

	// The functions of the device (loaded by the path tracer's Init)
	extern RayTracingFunctions Ext;

}
