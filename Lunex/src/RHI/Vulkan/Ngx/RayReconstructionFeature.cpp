#include "stpch.h"
#include "RayReconstructionFeature.h"

#include "RHI/Vulkan/VulkanContext.h"
#include "Log/Log.h"

#ifdef LNX_HAS_DLSS
#include "NgxCommon.h"
#include <nvsdk_ngx_helpers_dlssd_vk.h>
#endif

namespace Lunex::RHI::Vk::Ngx {

#ifdef LNX_HAS_DLSS

	bool RayReconstructionFeature::Ensure(VkCommandBuffer cmd, uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight, DlssQuality quality) {
		const NgxFeatureKey key{ renderWidth, renderHeight, outputWidth, outputHeight, quality };
		if (IsCurrent(key)) return IsCreated();
		BeginCreate(key);
		NVSDK_NGX_Parameter* params = Detail::Parameters();
		if (!IsRayReconstructionAvailable() || !params) return false;

		NVSDK_NGX_DLSSD_Create_Params create{};
		create.InDenoiseMode = NVSDK_NGX_DLSS_Denoise_Mode_DLUnified;
		create.InRoughnessMode = NVSDK_NGX_DLSS_Roughness_Mode_Packed;
		create.InUseHWDepth = NVSDK_NGX_DLSS_Depth_Type_Linear;
		create.InWidth = renderWidth;
		create.InHeight = renderHeight;
		create.InTargetWidth = outputWidth;
		create.InTargetHeight = outputHeight;
		create.InPerfQualityValue = Common::Mode(quality);
		create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
		NVSDK_NGX_Handle* handle = nullptr;
		const NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSSD_EXT1(VulkanContext::Get().GetDevice(), cmd, 1, 1, &handle, params, &create);
		if (NVSDK_NGX_FAILED(r)) handle = nullptr;
		if (!Adopt(handle)) {
			LNX_LOG_WARN("DLSS ray reconstruction: could not create the feature for {0}x{1} -> {2}x{3} (0x{4:x})", renderWidth, renderHeight, outputWidth, outputHeight, static_cast<uint32_t>(r));
			return false;
		}
		return true;
	}

	bool RayReconstructionFeature::Evaluate(VkCommandBuffer cmd, const RayReconstructionInputs& in) {
		NVSDK_NGX_Parameter* params = Detail::Parameters();
		if (!m_Handle || !params) return false;
		NVSDK_NGX_Resource_VK color = Common::Resource(in.Color, false), diffuse = Common::Resource(in.DiffuseAlbedo, false);
		NVSDK_NGX_Resource_VK specular = Common::Resource(in.SpecularAlbedo, false), normals = Common::Resource(in.Normals, false);
		NVSDK_NGX_Resource_VK depth = Common::Resource(in.Depth, false), motion = Common::Resource(in.Motion, false);
		NVSDK_NGX_Resource_VK output = Common::Resource(in.Output, true);
		NVSDK_NGX_VK_DLSSD_Eval_Params eval{};
		eval.pInColor = &color;
		eval.pInDiffuseAlbedo = &diffuse;
		eval.pInSpecularAlbedo = &specular;
		eval.pInNormals = &normals;
		eval.pInDepth = &depth;
		eval.pInMotionVectors = &motion;
		eval.pInOutput = &output;
		eval.InJitterOffsetX = in.JitterX;
		eval.InJitterOffsetY = in.JitterY;
		eval.InRenderSubrectDimensions = { in.RenderWidth, in.RenderHeight };
		eval.InReset = in.Reset ? 1 : 0;
		eval.InMVScaleX = in.MotionScaleX;
		eval.InMVScaleY = in.MotionScaleY;
		// (NGX takes them as non-const; it only reads them)
		eval.pInWorldToViewMatrix = const_cast<float*>(in.WorldToView);
		eval.pInViewToClipMatrix = const_cast<float*>(in.ViewToClip);
		Common::FullBarrier(cmd);
		const NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSSD_EXT(cmd, m_Handle, params, &eval);
		Common::FullBarrier(cmd);
		if (NVSDK_NGX_FAILED(r)) {
			LogEvaluationFailure("DLSS ray reconstruction", static_cast<uint32_t>(r));
			return false;
		}
		return true;
	}

#else

	bool RayReconstructionFeature::Ensure(VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t, DlssQuality) { return false; }
	bool RayReconstructionFeature::Evaluate(VkCommandBuffer, const RayReconstructionInputs&) { return false; }

#endif

}
