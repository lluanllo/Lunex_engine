#pragma once

/**
 * @file ViewTargets.h
 * @brief Images and per-frame buffers of one view (editor viewport, camera preview, each
 * offscreen preview slot). Images are created at the view's size and resized with it; the
 * optional ones (refraction copy, bloom chain, screen-space GI, flare, blur) on first use.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/MotionHistory.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <vector>

namespace Lunex::VulkanScene {

	// Per view and frame in flight
	struct FrameResources {
		DynamicBuffer Frame, Lights, Bones, Materials, GraphParams, Vertices2D, LocalShadows;
		VkDescriptorPool Pool = VK_NULL_HANDLE;    // reset at the start of each use of the slot
		VkDescriptorSet Set0 = VK_NULL_HANDLE, GraphSet = VK_NULL_HANDLE;
		Buffer Readback;                           // entity under the mouse
		bool ReadbackPending = false;
		Buffer RegionReadback;                     // entity IDs of a box selection (grows on demand)
		glm::ivec4 RegionPending{ 0 };             // rectangle copied into it (width 0 = none)
		bool TimestampsPending = false;
	};

	struct ViewTargets {
		Ref<VulkanTexture2D> HDR, Entity, Depth, Output, Mask, SceneColor;
		// G-buffer (shaders: lib/gbuffer.glsl) and what the lighting pass adds for the screen-space passes
		Ref<VulkanTexture2D> Emission, NormalRough, Surface, Albedo, Lobes, Velocity;
		Ref<VulkanTexture2D> Specular, SSR;                // reflection weight (lighting pass), reflections
		Ref<VulkanTexture2D> GITrace, GIHistory[2], GIFilter;   // screen-space GI (half resolution, on demand)
		bool GIValid = false;
		glm::mat4 GIPrevViewProj{ 1.0f };
		Ref<VulkanTexture2D> Flare, Blur;                  // lens flare, depth of field (and motion blur)
		Ref<VulkanTexture2D> GodRays;                      // light shafts (half resolution, on demand)
		MotionHistory Motion;                              // last frame's camera and transforms
		Ref<VulkanTexture2D> TemporalHistory, TemporalNext; // temporal anti-aliasing (on demand)
		bool TemporalValid = false;
		Ref<VulkanTexture2D> ToneMapped;                   // 8-bit image FXAA reads (on demand)
		std::vector<Ref<VulkanTexture2D>> Bloom;
		uint32_t Width = 0, Height = 0;
		FrameResources Frames[kFramesInFlight];

		// Creates or resizes the images (the optional ones are dropped and made again on demand)
		void Resize(uint32_t w, uint32_t h);
		// Mipmapped copy of the opaque HDR image (refraction and screen-space source)
		const Ref<VulkanTexture2D>& GetSceneColor();
		void EnsureBloom(int levels);
		void EnsureGI();
		// Copies HDR into the scene color and builds its mips
		void CopyHDRToSceneColor(VkCommandBuffer cmd);
	};

}
