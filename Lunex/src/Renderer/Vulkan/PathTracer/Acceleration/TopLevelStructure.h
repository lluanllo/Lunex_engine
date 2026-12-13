#pragma once

/**
 * @file TopLevelStructure.h
 * @brief Top level structure of one view and frame slot: instances written by the CPU, the
 * structure rebuilt every frame (or kept when nothing in it changed).
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

#include <vector>

namespace Lunex::PathTrace {

	struct TopLevelStructure {
		VkAccelerationStructureKHR Handle = VK_NULL_HANDLE;
		Buf Storage, Scratch, Instances;
		uint32_t Capacity = 0;
		uint64_t Hash = 0, Generation = 0;

		// Writes the instances and builds it. `generation` is that of the bottom level structures;
		// with skipStill the build is skipped when the instances and the generation are those it was
		// built with. Returns whether it was skipped
		bool Build(VkCommandBuffer cmd, const std::vector<VkAccelerationStructureInstanceKHR>& instances, uint64_t generation, bool skipStill);
	};

}
