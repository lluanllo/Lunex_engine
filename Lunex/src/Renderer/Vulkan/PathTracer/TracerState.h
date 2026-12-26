#pragma once

/**
 * @file TracerState.h
 * @brief Everything the path tracer keeps between frames, one collaborator per concern. The
 * facade (VulkanPathTracer) owns one and the stages of a frame (Stages/TraceStages.h) work on it.
 */

#include "Renderer/Vulkan/PathTracer/Acceleration/AccelerationStructures.h"
#include "Renderer/Vulkan/PathTracer/Cache/RadianceCache.h"
#include "Renderer/Vulkan/PathTracer/Caustics/CausticPhotons.h"
#include "Renderer/Vulkan/PathTracer/Lights/EmissiveMeshes.h"
#include "Renderer/Vulkan/PathTracer/Lights/EnvironmentSampling.h"
#include "Renderer/Vulkan/PathTracer/Lights/LightLists.h"
#include "Renderer/Vulkan/PathTracer/Output/CaptureWriter.h"
#include "Renderer/Vulkan/PathTracer/Paths/SplitPathBuffers.h"
#include "Renderer/Vulkan/PathTracer/Pipelines/MaterialPipelineCompiler.h"
#include "Renderer/Vulkan/PathTracer/Pipelines/ReorderGovernor.h"
#include "Renderer/Vulkan/PathTracer/Pipelines/TracerPipelines.h"
#include "Renderer/Vulkan/PathTracer/Resources/BindlessTextures.h"
#include "Renderer/Vulkan/PathTracer/View/TraceView.h"

namespace Lunex::PathTrace {

	struct TracerState {
		bool Failed = false;
		uint64_t Tick = 0;                    // frames traced (any view)

		TracerPipelines Pipelines;
		MaterialPipelineCompiler Materials;
		uint32_t MissingMaterials = ~0u;      // of the last scene seen, still compiling (none seen yet: all of them)
		BindlessTextures Textures;
		ReorderGovernor Governors[kMaxViews];
		int LastArm = -1, ArmAge = 0;
		bool SlowPathTold = false;            // the log says once that a real-time frame could not use the split paths

		AccelerationStructures Structures;
		EmissiveMeshes Emitters;
		LightLists Lights;                    // which punctual lights reach each part of the scene
		EnvironmentSampling Environment;
		RadianceCache Cache;
		CausticPhotons Caustics;
		SplitPathBuffers Paths;

		TraceView Views[kMaxViews];
		TraceView ProbeView;                  // light of the raster engine: probes, caustics (VulkanPathTracer::TraceRasterLight)
		CaptureWriter Captures;

		// Every resource; false when one that is needed could not be made
		bool Init();
		// What has not been used for a while (every 128 ticks)
		void Purge();
		// Every view traces its next image from scratch
		void InvalidateViews() { for (TraceView& v : Views) v.StateHash = 0; ProbeView.StateHash = 0; }
	};

}
