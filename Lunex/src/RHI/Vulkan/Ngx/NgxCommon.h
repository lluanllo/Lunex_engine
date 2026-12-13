#pragma once

/**
 * @file NgxCommon.h
 * @brief Helpers of the NGX feature implementations (only with the DLSS SDK: include it from
 * their .cpp files under LNX_HAS_DLSS).
 */

#include "RHI/Vulkan/Ngx/NgxFeature.h"

#include <nvsdk_ngx_vk.h>
#include <nvsdk_ngx_helpers_vk.h>   // (before the ray reconstruction helpers: they build on it)

namespace Lunex::RHI::Vk::Ngx::Common {

	// NGX records compute work of its own: everything before it is visible to it, and what it
	// writes to what comes after
	void FullBarrier(VkCommandBuffer cmd);

	NVSDK_NGX_Resource_VK Resource(const DlssImage& image, bool write);

	NVSDK_NGX_PerfQuality_Value Mode(DlssQuality quality);

}
