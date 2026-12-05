#pragma once

/**
 * @file TraceUtilities.h
 * @brief Small helpers of the path tracer: the hash of its state and keys, the Halton jitter,
 * global memory barriers and the micromap pipeline flag.
 */

#include "RHI/Vulkan/VulkanContext.h"

#include <cstdint>
#include <string>

namespace Lunex::PathTrace {

	constexpr uint64_t kHashSeed = 1469598103934665603ull;

	uint64_t Hash(uint64_t h, const void* data, size_t size);
	template<typename T> uint64_t Hash(uint64_t h, const T& v) { return Hash(h, &v, sizeof(T)); }

	float Halton(uint32_t i, uint32_t base);

	// Ray tracing pipelines must say they trace opacity micromaps when the device has them
	VkPipelineCreateFlags MicromapFlag();

	void MemoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 src, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dst, VkAccessFlags2 dstAccess);

	std::string ReplaceAll(std::string s, const std::string& from, const std::string& to);

}
