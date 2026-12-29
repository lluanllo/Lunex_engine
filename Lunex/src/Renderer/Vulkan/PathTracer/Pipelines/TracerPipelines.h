#pragma once

/**
 * @file TracerPipelines.h
 * @brief Layouts of the path tracer and its compute pipelines: skinning, the wavefront passes of
 * the split paths (they trace inline), the radiance cache, the two versions of the denoiser,
 * the guides of DLSS ray reconstruction, composition and resolve.
 *
 * Set 0: the frame (scene, buffers, images of the view; 25 / 26: points and rays of the raster's light
 * probes); set 1: every texture (bindless).
 * Push constants: 32 bytes for compute, 16 more for ray generation (offset 32).
 */

#include "RHI/Vulkan/VulkanContext.h"

namespace Lunex::PathTrace {

	struct TracerPipelines {
		VkDescriptorSetLayout Set0Layout = VK_NULL_HANDLE, Set1Layout = VK_NULL_HANDLE;
		VkPipelineLayout Layout = VK_NULL_HANDLE, SkinLayout = VK_NULL_HANDLE;

		// ---- Geometry ----
		VkPipeline SkinPipe = VK_NULL_HANDLE, WindPipe = VK_NULL_HANDLE;
		// ---- Denoiser (first version) ----
		VkPipeline DetectPipe = VK_NULL_HANDLE, DetectTilesPipe = VK_NULL_HANDLE, TemporalPipe = VK_NULL_HANDLE, DirectPipe = VK_NULL_HANDLE, AtrousPipe = VK_NULL_HANDLE;
		// ---- Denoiser (second version; wavelet: steps 1, 2, 4, any) ----
		VkPipeline Detect2Pipe = VK_NULL_HANDLE, DetectSumPipe = VK_NULL_HANDLE, Temporal2Pipe = VK_NULL_HANDLE, Direct2Pipe = VK_NULL_HANDLE, Atrous2Pipe[4] = {};
		// ---- Output ----
		VkPipeline CompositePipe = VK_NULL_HANDLE, ResolvePipe = VK_NULL_HANDLE;
		// ---- DLSS ray reconstruction: its guides, then the bloom alpha of its image (optional) ----
		VkPipeline ReconstructGuidesPipe = VK_NULL_HANDLE, ReconstructFinishPipe = VK_NULL_HANDLE;
		// ---- Radiance cache ----
		VkPipeline CachePipe = VK_NULL_HANDLE;
		// ---- Wavefront (compute passes that trace inline) ----
		VkPipeline ProbePipe = VK_NULL_HANDLE, BouncePipe = VK_NULL_HANDLE, BounceMorePipe = VK_NULL_HANDLE, BounceWavePipe = VK_NULL_HANDLE, ShadeHitPipe = VK_NULL_HANDLE,
			SplitArgsPipe = VK_NULL_HANDLE, FinishPipe = VK_NULL_HANDLE;
		// Shading of the visible surfaces: packed records | nothing behind glass or in mirrors; ShadePipe = all of them built
		VkPipeline ShadeVariants[4] = {}, ShadePipe = VK_NULL_HANDLE;

		void CreateLayouts();
		// False when one that is always needed failed
		bool CreatePipelines();

		bool HasReconstruction() const { return ReconstructGuidesPipe && ReconstructFinishPipe; }
		bool HasSecondFilter() const { return Detect2Pipe && DetectSumPipe && Temporal2Pipe && Direct2Pipe && Atrous2Pipe[0] && Atrous2Pipe[1] && Atrous2Pipe[2] && Atrous2Pipe[3]; }
	};

}
