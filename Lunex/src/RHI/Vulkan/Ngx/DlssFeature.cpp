#include "stpch.h"
#include "DlssFeature.h"

#include "RHI/Vulkan/VulkanContext.h"
#include "Log/Log.h"

#ifdef LNX_HAS_DLSS
#include "NgxCommon.h"
#endif

namespace Lunex::RHI::Vk::Ngx {

#ifdef LNX_HAS_DLSS

	bool DlssFeature::Ensure(VkCommandBuffer cmd, uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight, DlssQuality quality, int model) {
		const NgxFeatureKey key{ renderWidth, renderHeight, outputWidth, outputHeight, quality, model };
		if (IsCurrent(key)) return IsCreated();
		BeginCreate(key);
		NVSDK_NGX_Parameter* params = Detail::Parameters();
		if (!IsDlssAvailable() || !params) return false;

		// The network: the preset hint of every mode (the parameters are shared, so it is always written)
		const unsigned int preset = model == 1 ? NVSDK_NGX_DLSS_Hint_Render_Preset_E : NVSDK_NGX_DLSS_Hint_Render_Preset_Default;
		for (const char* mode : { NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
			NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
			NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance })
			NVSDK_NGX_Parameter_SetUI(params, mode, preset);
		NVSDK_NGX_DLSS_Create_Params create{};
		create.Feature.InWidth = renderWidth;
		create.Feature.InHeight = renderHeight;
		create.Feature.InTargetWidth = outputWidth;
		create.Feature.InTargetHeight = outputHeight;
		create.Feature.InPerfQualityValue = Common::Mode(quality);
		// Linear HDR in, motion vectors at the render resolution without the jitter, depth 0 = near;
		// the exposure is applied later by the composite
		create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
		NVSDK_NGX_Handle* handle = nullptr;
		const NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT1(VulkanContext::Get().GetDevice(), cmd, 1, 1, &handle, params, &create);
		if (NVSDK_NGX_FAILED(r)) handle = nullptr;
		if (!Adopt(handle)) {
			LNX_LOG_WARN("DLSS: could not create the feature for {0}x{1} -> {2}x{3} (0x{4:x})", renderWidth, renderHeight, outputWidth, outputHeight, static_cast<uint32_t>(r));
			return false;
		}
		return true;
	}

	bool DlssFeature::Evaluate(VkCommandBuffer cmd, const DlssInputs& in) {
		NVSDK_NGX_Parameter* params = Detail::Parameters();
		if (!m_Handle || !params) return false;
		NVSDK_NGX_Resource_VK color = Common::Resource(in.Color, false), depth = Common::Resource(in.Depth, false);
		NVSDK_NGX_Resource_VK motion = Common::Resource(in.Motion, false), output = Common::Resource(in.Output, true);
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
		Common::FullBarrier(cmd);
		const NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, m_Handle, params, &eval);
		Common::FullBarrier(cmd);
		if (NVSDK_NGX_FAILED(r)) {
			LogEvaluationFailure("DLSS", static_cast<uint32_t>(r));
			return false;
		}
		return true;
	}

#else

	bool DlssFeature::Ensure(VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t, DlssQuality, int) { return false; }
	bool DlssFeature::Evaluate(VkCommandBuffer, const DlssInputs&) { return false; }

#endif

}
