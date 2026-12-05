#include "stpch.h"
#include "RayTracingFunctions.h"

namespace Lunex::PathTrace {

	RayTracingFunctions Ext;

	bool RayTracingFunctions::Load(VkDevice d) {
		using namespace RHI::Vk;
		#define LNX_LOAD(field, name) field = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(d, #name))
		LNX_LOAD(CreateAS, vkCreateAccelerationStructureKHR);
		LNX_LOAD(DestroyAS, vkDestroyAccelerationStructureKHR);
		LNX_LOAD(BuildSizes, vkGetAccelerationStructureBuildSizesKHR);
		LNX_LOAD(ASAddress, vkGetAccelerationStructureDeviceAddressKHR);
		LNX_LOAD(CmdBuild, vkCmdBuildAccelerationStructuresKHR);
		LNX_LOAD(CmdCopyAS, vkCmdCopyAccelerationStructureKHR);
		LNX_LOAD(CmdWriteProperties, vkCmdWriteAccelerationStructuresPropertiesKHR);
		LNX_LOAD(CreatePipelines, vkCreateRayTracingPipelinesKHR);
		LNX_LOAD(GroupHandles, vkGetRayTracingShaderGroupHandlesKHR);
		LNX_LOAD(CmdTrace, vkCmdTraceRaysKHR);
		if (VulkanContext::Get().HasOpacityMicromaps()) {
			LNX_LOAD(CreateMicromap, vkCreateMicromapEXT);
			LNX_LOAD(DestroyMicromap, vkDestroyMicromapEXT);
			LNX_LOAD(CmdBuildMicromaps, vkCmdBuildMicromapsEXT);
			LNX_LOAD(MicromapSizes, vkGetMicromapBuildSizesEXT);
		}
		LNX_LOAD(CmdTraceIndirect, vkCmdTraceRaysIndirectKHR);
		LNX_LOAD(StackSize, vkGetRayTracingShaderGroupStackSizeKHR);
		#undef LNX_LOAD
		return CreateAS && DestroyAS && BuildSizes && ASAddress && CmdBuild && CmdCopyAS && CmdWriteProperties && CreatePipelines && GroupHandles && CmdTrace;
	}

}
