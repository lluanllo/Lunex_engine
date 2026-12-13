#include "stpch.h"
#include "UpscalerSupport.h"

#include "RHI/Vulkan/VulkanContext.h"
#include "RHI/Vulkan/Ngx/NgxRuntime.h"

namespace Lunex::Upscaling {

	bool IsDlssAvailable() { return RHI::Vk::VulkanContext::IsActive() && RHI::Vk::Ngx::IsDlssAvailable(); }

	std::string GetDlssStatus() {
		if (!RHI::Vk::VulkanContext::IsActive()) return "DLSS needs the Vulkan renderer";
		return RHI::Vk::Ngx::GetDlssStatus();
	}

	bool IsRayReconstructionAvailable() { return RHI::Vk::VulkanContext::IsActive() && RHI::Vk::Ngx::IsRayReconstructionAvailable(); }

	std::string GetRayReconstructionStatus() {
		if (!RHI::Vk::VulkanContext::IsActive()) return "DLSS needs the Vulkan renderer";
		return RHI::Vk::Ngx::GetRayReconstructionStatus();
	}

}
