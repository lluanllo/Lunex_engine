#include "stpch.h"
#include "DlssFeature.h"

#include "RHI/Vulkan/VulkanContext.h"
#include "Log/Log.h"

#ifdef LNX_HAS_DLSS
#include <nvsdk_ngx_vk.h>
#include <nvsdk_ngx_helpers_vk.h>
#endif

namespace Lunex::RHI::Vk::Ngx {

	DlssFeature::~DlssFeature() { Release(); }

#ifdef LNX_HAS_DLSS

	namespace {
		// NGX records compute work of its own: everything before it is visible to it, and what it
		// writes to what comes after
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

	bool DlssFeature::Ensure(VkCommandBuffer cmd, uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight, DlssQuality quality) {
		const bool same = renderWidth == m_RenderWidth && renderHeight == m_RenderHeight && outputWidth == m_OutputWidth &&
			outputHeight == m_OutputHeight && quality == m_Quality;
		if (same && (m_Handle || m_Failed)) return m_Handle != nullptr;
		Release();
		m_RenderWidth = renderWidth; m_RenderHeight = renderHeight;
		m_OutputWidth = outputWidth; m_OutputHeight = outputHeight;
		m_Quality = quality;
		m_Failed = true;
		NVSDK_NGX_Parameter* params = Detail::Parameters();
		if (!IsDlssAvailable() || !params) return false;

		NVSDK_NGX_DLSS_Create_Params create{};
		create.Feature.InWidth = renderWidth;
		create.Feature.InHeight = renderHeight;
		create.Feature.InTargetWidth = outputWidth;
		create.Feature.InTargetHeight = outputHeight;
		create.Feature.InPerfQualityValue = Mode(quality);
		// Linear HDR in, motion vectors at the render resolution without the jitter, depth 0 = near;
		// the exposure is applied later by the composite
		create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
		const NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT1(VulkanContext::Get().GetDevice(), cmd, 1, 1, &m_Handle, params, &create);
		if (NVSDK_NGX_FAILED(r) || !m_Handle) {
			m_Handle = nullptr;
			LNX_LOG_WARN("DLSS: could not create the feature for {0}x{1} -> {2}x{3} (0x{4:x})", renderWidth, renderHeight, outputWidth, outputHeight, static_cast<uint32_t>(r));
			return false;
		}
		m_Failed = false;
		Detail::Track(this);
		return true;
	}

	bool DlssFeature::Evaluate(VkCommandBuffer cmd, const DlssInputs& in) {
		NVSDK_NGX_Parameter* params = Detail::Parameters();
		if (!m_Handle || !params) return false;
		NVSDK_NGX_Resource_VK color = Resource(in.Color, false), depth = Resource(in.Depth, false);
		NVSDK_NGX_Resource_VK motion = Resource(in.Motion, false), output = Resource(in.Output, true);
		NVSDK_NGX_VK_DLSS_Eval_Params eval{};
		eval.Feature.pInColor = &color;
		eval.Feature.pInOutput = &output;
		eval.pInDepth = &depth;
		eval.pInMotionVectors = &motion;
		eval.InJitterOffsetX = in.JitterX;
		eval.InJitterOffsetY = in.JitterY;
		eval.InRenderSubrectDimensions = { in.Color.Width, in.Color.Height };
		eval.InReset = in.Reset ? 1 : 0;
		eval.InMVScaleX = in.MotionScaleX;
		eval.InMVScaleY = in.MotionScaleY;
		FullBarrier(cmd);
		const NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, m_Handle, params, &eval);
		FullBarrier(cmd);
		if (NVSDK_NGX_FAILED(r)) {
			static bool s_Logged = false;
			if (!s_Logged) LNX_LOG_WARN("DLSS: evaluation failed (0x{0:x})", static_cast<uint32_t>(r));
			s_Logged = true;
			return false;
		}
		return true;
	}

	void DlssFeature::Release() {
		if (!m_Handle) return;
		Detail::Untrack(this);
		NVSDK_NGX_Handle* handle = m_Handle;
		m_Handle = nullptr;
		VulkanContext::Get().DeferDelete([handle] { if (Detail::IsRunning()) NVSDK_NGX_VULKAN_ReleaseFeature(handle); });
	}

	void DlssFeature::ReleaseNow() {
		if (!m_Handle) return;
		Detail::Untrack(this);
		NVSDK_NGX_VULKAN_ReleaseFeature(m_Handle);
		m_Handle = nullptr;
	}

#else

	bool DlssFeature::Ensure(VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t, DlssQuality) { return false; }
	bool DlssFeature::Evaluate(VkCommandBuffer, const DlssInputs&) { return false; }
	void DlssFeature::Release() {}
	void DlssFeature::ReleaseNow() {}

#endif

}
