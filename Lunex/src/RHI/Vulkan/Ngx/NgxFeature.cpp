#include "stpch.h"
#include "NgxFeature.h"

#include "RHI/Vulkan/VulkanContext.h"
#include "Log/Log.h"

#ifdef LNX_HAS_DLSS
#include "NgxCommon.h"
#endif

namespace Lunex::RHI::Vk::Ngx {

	NgxFeature::~NgxFeature() { Release(); }

#ifdef LNX_HAS_DLSS

	namespace Common {

		void FullBarrier(VkCommandBuffer cmd) {
			VkMemoryBarrier2 b{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
			b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
			b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
			b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
			VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
			dep.memoryBarrierCount = 1;
			dep.pMemoryBarriers = &b;
			vkCmdPipelineBarrier2(cmd, &dep);
		}

		NVSDK_NGX_Resource_VK Resource(const DlssImage& image, bool write) {
			const VkImageSubresourceRange range{ static_cast<VkImageAspectFlags>(image.Depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1 };
			return NVSDK_NGX_Create_ImageView_Resource_VK(image.View, image.Image, range, image.Format, image.Width, image.Height, write);
		}

		NVSDK_NGX_PerfQuality_Value Mode(DlssQuality q) {
			switch (q) {
				case DlssQuality::DLAA: return NVSDK_NGX_PerfQuality_Value_DLAA;
				case DlssQuality::Balanced: return NVSDK_NGX_PerfQuality_Value_Balanced;
				case DlssQuality::Performance: return NVSDK_NGX_PerfQuality_Value_MaxPerf;
				case DlssQuality::UltraPerformance: return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
				default: return NVSDK_NGX_PerfQuality_Value_MaxQuality;
			}
		}

	}

	void NgxFeature::BeginCreate(const NgxFeatureKey& key) {
		Release();
		m_Key = key;
		m_Failed = true;
	}

	bool NgxFeature::Adopt(NVSDK_NGX_Handle* handle) {
		m_Handle = handle;
		if (!handle) return false;
		m_Failed = false;
		Detail::Track(this);
		return true;
	}

	void NgxFeature::LogEvaluationFailure(const char* feature, uint32_t result) {
		if (!m_LoggedFailure) LNX_LOG_WARN("{0}: evaluation failed (0x{1:x})", feature, result);
		m_LoggedFailure = true;
	}

	void NgxFeature::Release() {
		if (!m_Handle) return;
		Detail::Untrack(this);
		NVSDK_NGX_Handle* handle = m_Handle;
		m_Handle = nullptr;
		VulkanContext::Get().DeferDelete([handle] { if (Detail::IsRunning()) NVSDK_NGX_VULKAN_ReleaseFeature(handle); });
	}

	void NgxFeature::ReleaseNow() {
		if (!m_Handle) return;
		Detail::Untrack(this);
		NVSDK_NGX_VULKAN_ReleaseFeature(m_Handle);
		m_Handle = nullptr;
	}

#else

	void NgxFeature::BeginCreate(const NgxFeatureKey& key) { m_Key = key; m_Failed = true; }
	bool NgxFeature::Adopt(NVSDK_NGX_Handle*) { return false; }
	void NgxFeature::LogEvaluationFailure(const char*, uint32_t) {}
	void NgxFeature::Release() {}
	void NgxFeature::ReleaseNow() {}

#endif

}
