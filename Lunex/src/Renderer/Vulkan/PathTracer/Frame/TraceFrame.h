#pragma once

/**
 * @file TraceFrame.h
 * @brief What the stages of one traced frame share: the context they record with, the instances
 * of the scene as the rays see them, and what the frame decided to do (the plan).
 */

#include "Renderer/Vulkan/PathTracer/Acceleration/OpacityMicromapBaker.h"
#include "Renderer/Vulkan/PathTracer/Lights/LightTree.h"
#include "Renderer/Vulkan/PathTracer/TracerState.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceUtilities.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"

#include <vector>

namespace Lunex::PathTrace {

	using TracerStatistics = VulkanPathTracer::Statistics;

	struct FrameContext {
		VkCommandBuffer Cmd = VK_NULL_HANDLE;
		TracerState& State;
		TraceView& View;
		FrameSlot& Slot;
		const PathTraceInput& In;
		const PathTracerConfig& Cfg;
		TracerStatistics& Stats;
		// Set 0 of the frame slot, set 1 (bindless textures)
		VkDescriptorSet Sets[2] = {};
		// Light probes of the raster (TraceRasterLight): their points and the rays written back
		VkBuffer ProbePoints = VK_NULL_HANDLE, ProbeRays = VK_NULL_HANDLE;
		// Its reflections (TraceRasterReflections): their rays and what they find
		VkBuffer ReflectRays = VK_NULL_HANDLE, ReflectHits = VK_NULL_HANDLE;

		bool IsMainView() const { return In.View == 0; }
		bool IsPerspective() const { return In.Projection[3][3] < 0.5f; }
		// GPU timestamp `query` of the slot's pool
		void Stamp(uint32_t query) const { vkCmdWriteTimestamp2(Cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, Slot.Times, query); }
		// Binds a compute pipeline with the frame's sets
		void BindCompute(VkPipeline pipeline) const;
		// Buffer of the lights as records (null when it is not all there)
		const LightRecord* LightRecords() const;
	};

	// An object that may focus light (caustics)
	struct CausticCaster { int Instance; glm::vec3 Center; float Radius; float Seen; };

	// The scene as the rays see it this frame
	struct SceneInstances {
		std::vector<GPUInstance> Instances;
		std::vector<VkAccelerationStructureInstanceKHR> Tlas;
		EmissiveLights Emissive;
		std::vector<uint64_t> Ids;                // identity of every instance over frames
		std::vector<CausticCaster> Casters;
		std::vector<Blas*> Fresh;                 // bottom level structures built this frame
		MicromapBake Bake;                        // opacity micromap made this frame
		uint32_t Triangles = 0;
		uint64_t State = kHashSeed;               // of everything that changes the image
		// Counted before the placeholders (the buffers are never empty)
		uint32_t Decals = 0;                      // the last ones of Instances: boxes with a material, of no mesh
		uint32_t InstanceCount = 0, EmissiveCount = 0, TlasCount = 0;
		LightTree Tree;
		bool UseTree = false;
	};

	// What this frame does
	struct FramePlan {
		// ---- Decided before the scene is gathered ----
		float TracedScale = 1.0f;
		int DlssMode = 0;                         // with Reconstruct: RHI::Vk::Ngx::DlssQuality
		bool LowRes = false;                      // fewer rays while something moves
		uint32_t W = 1, H = 1;                    // traced size
		bool Caustics = false;
		bool Reconstruct = false;                 // DLSS ray reconstruction denoises and upscales (traced size: its quality mode)
		// ---- Decided with the scene ----
		bool Still = false, Lens = false, Debug = false, Buffers = false;
		bool Accumulate = false, Done = false;    // Done: the still image is converged, nothing is traced
		bool UseCache = false, Through = false, Direct = false, Reuse = false;
		bool Split = false, Shade = false, PerSample = false, Adaptive = false, Seconds = false, Chain = false, One = false, Packed = false;
		bool Air = false;                         // the air up to the visible surfaces, in a pass of its own (split paths of real time)
		bool LensTrace = false;
		uint32_t Spp = 1, MostMore = 0, Waves = 0;
		// ---- Sizes of the split paths ----
		uint32_t Batch = 1;
		VkDeviceSize Extra = 0, Ways = 0, Jobs = 0, WaveHits = 0;   // records of the paths only some pixels take, of the ways through glass, light jobs, wave hits
	};

	// Who throws light at whom, and how many photons
	struct CausticPlan {
		std::vector<GPUCausticPair> Pairs;
		uint32_t Photons = 0;
	};

}
