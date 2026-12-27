#pragma once

/**
 * @file TraceView.h
 * @brief What the path tracer keeps per view: its images (radiance, guides, histories of the
 * denoiser, accumulation, output), the history of the camera and of the instances, what the
 * adaptive passes learnt, and per frame in flight its descriptor set, buffers, top level
 * structure, timestamps and readbacks.
 */

#include "Renderer/TransformHistory.h"
#include "Renderer/Vulkan/PathTracer/Acceleration/TopLevelStructure.h"
#include "Renderer/Vulkan/PathTracer/TraceGpuTypes.h"
#include "RHI/Vulkan/VulkanTexture.h"
#include "RHI/Vulkan/Ngx/RayReconstructionFeature.h"

#include <vector>

namespace Lunex::PathTrace {

	struct FrameSlot {
		VkDescriptorPool Pool = VK_NULL_HANDLE;
		VkDescriptorSet Set = VK_NULL_HANDLE;
		// Written by the CPU...
		Buf Frame, Instances, Emissive, LightTree, LightLists, Pairs, Gas;
		// ...and copied to video memory: reading it over PCIe for every hit is very slow
		Buf GpuFrame, GpuInstances, GpuEmissive, GpuLightTree, GpuLightLists, GpuLights, GpuMaterials, GpuParams, GpuPairs, GpuVolumes, GpuGas;
		uint32_t LightListsVersion = 0;       // the ones in video memory (LightLists::GetVersion)
		TopLevelStructure Top;
		// ---- Timestamps of the frame ----
		VkQueryPool Times = VK_NULL_HANDLE;
		bool TimesPending = false;
		uint32_t Batches = 0;
		bool Filtered = false, Composed = false, Probed = false;
		int Arm = 0, ArmAge = 0;
		float MegaPixels = 1.0f;
		// ---- Counters (rays, ticks, how many things the split passes made) ----
		Buf Counters, CountersRead;
		bool CountersPending = false;
		// What the frame asked for, to read what it got
		bool Seconds = false;
		bool Packed = false;
		float RoundSamples = 0.0f;   // of the last round of samples
		bool CacheUsed = false;
		float Adapted = 0.0f, AdaptedPixels = 0.0f;   // paths more per pixel that were asked for
		// ---- What the paths found on every instance (caustic casters) ----
		Buf Seen, SeenRead;
		std::vector<uint64_t> SeenIds;        // instances of the readback
	};

	struct TraceView {
		uint32_t Width = 0, Height = 0;       // of the images
		bool FilterImages = false;            // those of the Lunex filter are whole
		uint32_t TracedW = 0, TracedH = 0;    // part of them in use
		Ref<VulkanTexture2D> Images[ImageCount];
		FrameSlot Slots[kFramesInFlight];
		TransformHistory Models;              // instance transforms
		glm::mat4 PrevViewProj{ 1.0f };
		glm::vec4 PrevRay[3] = {};
		glm::vec3 PrevCamPos{ 0.0f };
		uint64_t StateHash = 0;
		uint64_t LastTick = 0;
		uint32_t Accumulated = 0, StillFrames = 0;
		uint64_t FrameIndex = 0;
		// ---- What the split passes learnt (smoothed peaks) ----
		bool ManyGoOn = false;
		float AdaptScale = 500.0f, SecondPaths = 0.0f, GoOn = 0.2f, Ways = 0.0f, LightJobs = 0.0f, WaveHits = 0.0f;
		// ---- Reservoirs of the reused direct light ----
		Buf Reservoirs;
		bool ReservoirsValid = false;
		uint64_t ReservoirIds = 0;
		bool HistoryValid = false, TaaValid = false, LensResolved = false, SecondFilter = false;
		// ---- DLSS ray reconstruction (when it denoises) ----
		RHI::Vk::Ngx::RayReconstructionFeature Reconstruction;
		bool ReconstructionValid = false;     // it has a history of this view
		bool ReconstructionFailed = false;    // asked for and could not run: the Lunex filter does it

		// Descriptor pool + set and timestamp queries of every frame slot
		bool Create(VkDescriptorSetLayout set0Layout);
		// Images of w x h (a new size forgets every history). `filter`: those that only the Lunex filter and the
		// accumulation use too; without it they are of one pixel (what a shader writes out of them is dropped)
		void EnsureImages(uint32_t w, uint32_t h, bool filter);
		// The next image starts again (histories, accumulation)
		void ResetHistory();
	};

}
