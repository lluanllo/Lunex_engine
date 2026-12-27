#pragma once

/**
 * @file RayTracingLibraries.h
 * @brief Pipeline libraries of the ray tracing pipeline and their linking.
 *
 * The base library holds the kBaseGroups general groups, in this order: path raygen, miss, shadow
 * miss, then the raygens of the radiance cache, caustics, direct light, reservoirs, split paths
 * (first, next), opacity micromaps, visible surfaces, what is left, ways through glass, light
 * jobs, one sample per thread, hits of the waves, the wave jobs, the light probes of the raster,
 * the air in front of the visible surfaces and the reflections of the raster.
 * A material library holds three groups: hit group (closest hit + any hit for alpha), shadow hit
 * group (any hit) and the callable of its emission.
 */

#include "RHI/Vulkan/VulkanContext.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex::PathTrace {

	// One material to compile (generated GLSL of a node graph, or the classic materials)
	struct MaterialJob {
		uint64_t Key = 0;                    // 0 = classic materials
		std::string Source;
		bool AnyHit = false, ShadowHit = false, Blended = false, Derivatives = false;
		bool Decal = false;                  // its callable answers for decals too
		bool OnlyCallable = false;           // no surface has it (decals)
	};

	// Null on errors. reorder: kind of invocation reordering (0 = none); count: count the rays
	VkPipeline BuildBaseLibrary(int reorder, bool count, VkPipelineLayout layout);
	VkPipeline BuildMaterialLibrary(const MaterialJob& job, VkPipelineLayout layout);
	// Base first, then the materials in the order of their groups. Null on errors
	VkPipeline LinkLibraries(const std::vector<VkPipeline>& libraries, VkPipelineLayout layout);

}
