#pragma once

/**
 * @file RayReconstructionFeature.h
 * @brief One DLSS ray reconstruction instance: denoises a noisy path traced image and brings it
 * to the output resolution in one pass, guided by the albedos, normals, roughness, depth and
 * motion of the first surfaces. Each traced view that uses it owns one.
 */

#include "RHI/Vulkan/Ngx/NgxFeature.h"

namespace Lunex::RHI::Vk::Ngx {

	struct RayReconstructionInputs {
		// At the render resolution (the part RenderWidth x RenderHeight of each image is read), general layout
		DlssImage Color;            // noisy radiance, linear
		DlssImage DiffuseAlbedo;
		DlssImage SpecularAlbedo;   // the reflectance seen from the camera
		DlssImage Normals;          // world space, roughness in w
		DlssImage Depth;            // linear (view space), first channel
		DlssImage Motion;           // RG
		DlssImage Output;           // output resolution, storage image, general layout
		uint32_t RenderWidth = 0, RenderHeight = 0;
		float JitterX = 0.0f, JitterY = 0.0f;            // sub-pixel offset of the samples, in render pixels
		float MotionScaleX = 1.0f, MotionScaleY = 1.0f;  // motion image value -> render pixels towards last frame
		const float* WorldToView = nullptr;              // 4x4, row-major with the vector on the left (a glm matrix as it is)
		const float* ViewToClip = nullptr;
		bool Reset = false;
	};

	class RayReconstructionFeature : public NgxFeature {
	public:
		bool Ensure(VkCommandBuffer cmd, uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight, DlssQuality quality);
		bool Evaluate(VkCommandBuffer cmd, const RayReconstructionInputs& inputs);
	};

}
