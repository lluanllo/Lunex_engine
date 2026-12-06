#pragma once

/**
 * @file DlssFeature.h
 * @brief One DLSS super resolution instance: a low-resolution, jittered HDR image plus its
 * depth and motion vectors in, the image at the output resolution out. Each view that upscales
 * owns one; it is made again when the sizes or the quality change.
 */

#include "RHI/Vulkan/Ngx/NgxRuntime.h"

#include <vulkan/vulkan.h>

struct NVSDK_NGX_Handle;

namespace Lunex::RHI::Vk::Ngx {

	struct DlssImage {
		VkImage Image = VK_NULL_HANDLE;
		VkImageView View = VK_NULL_HANDLE;
		VkFormat Format = VK_FORMAT_UNDEFINED;
		uint32_t Width = 0, Height = 0;
		bool Depth = false;
	};

	struct DlssInputs {
		DlssImage Color;     // render resolution, linear HDR, shader-read layout
		DlssImage Depth;     // render resolution, 0 = near, shader-read layout
		DlssImage Motion;    // render resolution, RG, shader-read layout
		DlssImage Output;    // output resolution, storage image, general layout
		float JitterX = 0.0f, JitterY = 0.0f;           // sub-pixel offset of the render, in its pixels
		float MotionScaleX = 1.0f, MotionScaleY = 1.0f; // motion image value -> pixels towards last frame
		bool Reset = false;  // no usable history (first frame, camera cut)
	};

	class DlssFeature {
	public:
		DlssFeature() = default;
		~DlssFeature();
		DlssFeature(const DlssFeature&) = delete;
		DlssFeature& operator=(const DlssFeature&) = delete;

		// Creates it for these sizes and quality unless it already is; records into `cmd`
		bool Ensure(VkCommandBuffer cmd, uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight, DlssQuality quality);
		bool Evaluate(VkCommandBuffer cmd, const DlssInputs& inputs);
		// Once the GPU is done with it
		void Release();
		// Right away: the device is idle (NGX shutting down)
		void ReleaseNow();
		bool IsCreated() const { return m_Handle != nullptr; }

	private:
		NVSDK_NGX_Handle* m_Handle = nullptr;
		uint32_t m_RenderWidth = 0, m_RenderHeight = 0, m_OutputWidth = 0, m_OutputHeight = 0;
		DlssQuality m_Quality = DlssQuality::Quality;
		bool m_Failed = false;   // the last creation failed for these settings: not retried every frame
	};

}
