#pragma once

/**
 * @file OpacityMicromapBaker.h
 * @brief Opacity micromaps of meshes whose alpha depends on the UV: at most one per frame, a ray
 * generation shader evaluates the material over every micro-triangle (triangles with the same
 * UVs share theirs), the micromap is built and the mesh's structure is rebuilt with it. It takes
 * the place of the plain one from the next frame on.
 */

#include "Renderer/Vulkan/PathTracer/Acceleration/AccelerationStructures.h"

namespace Lunex {
	struct PathTraceItem;
}

namespace Lunex::PathTrace {

	struct PipelineVariant;

	struct MicromapBake {
		// Chosen while gathering the instances
		Blas* Target = nullptr;
		const PathTraceItem* Item = nullptr;
		uint32_t Instance = 0;
		// Made by PrepareMicromapBake
		Buf Data, Params, Triangles;
		uint32_t Level = 0, Unique = 0, Count = 0;

		bool IsActive() const { return Target != nullptr; }
	};

	// Uploads what the bake reads (or gives up: too many different triangles, or nothing is traced this frame)
	void PrepareMicromapBake(MicromapBake& bake, bool traced);
	// Records it all (the frame's descriptor sets are bound with `layout`); false when there was nothing to bake
	bool BakeMicromap(VkCommandBuffer cmd, const PipelineVariant& variant, VkPipelineLayout layout, const VkDescriptorSet sets[2], MicromapBake& bake, AccelerationStructures& structures);

}
