#pragma once

/**
 * @file DlssFeature.h
 * @brief One DLSS super resolution instance: a low-resolution, jittered HDR image plus its
 * depth and motion vectors in, the image at the output resolution out. Each view that upscales
 * owns one; it is made again when the sizes or the quality change.
 */

#include "RHI/Vulkan/Ngx/NgxFeature.h"

namespace Lunex::RHI::Vk::Ngx {

	struct DlssInputs {
		DlssImage Color;     // render resolution, linear HDR, shader-read layout
		DlssImage Depth;     // render resolution, 0 = near, shader-read layout
		DlssImage Motion;    // render resolution, RG, shader-read layout
		DlssImage Output;    // output resolution, storage image, general layout
		float JitterX = 0.0f, JitterY = 0.0f;           // sub-pixel offset of the render, in its pixels
		float MotionScaleX = 1.0f, MotionScaleY = 1.0f; // motion image value -> pixels towards last frame
		bool Reset = false;  // no usable history (first frame, camera cut)
	};

	class DlssFeature : public NgxFeature {
	public:
		// Creates it for these sizes and quality unless it already is; records into `cmd`
		// model: 0 the transformer of DLSS 4 (NVIDIA's default, sharper), 1 the convolutional network of DLSS 3
		// (about half the cost: 1.6 ms instead of 2.9 at 3440x1440 on an RTX 4070 laptop)
		bool Ensure(VkCommandBuffer cmd, uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight, DlssQuality quality, int model = 0);
		bool Evaluate(VkCommandBuffer cmd, const DlssInputs& inputs);
	};

}
