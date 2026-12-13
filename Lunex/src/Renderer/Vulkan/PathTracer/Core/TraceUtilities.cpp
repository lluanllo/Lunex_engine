#include "stpch.h"
#include "TraceUtilities.h"

#include <cstring>

namespace Lunex::PathTrace {

	using namespace RHI::Vk;

	uint64_t Hash(uint64_t h, const void* data, size_t size) {
		const uint8_t* p = static_cast<const uint8_t*>(data);
		size_t i = 0;
		for (; i + 8 <= size; i += 8) { uint64_t v; std::memcpy(&v, p + i, 8); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
		for (; i < size; i++) h = (h ^ p[i]) * 1099511628211ull;
		return h;
	}

	float Halton(uint32_t i, uint32_t base) {
		float f = 1.0f, r = 0.0f;
		while (i > 0) { f /= static_cast<float>(base); r += f * static_cast<float>(i % base); i /= base; }
		return r;
	}

	VkPipelineCreateFlags MicromapFlag() { return VulkanContext::Get().HasOpacityMicromaps() ? VK_PIPELINE_CREATE_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT : 0; }

	void MemoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 src, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dst, VkAccessFlags2 dstAccess) {
		VkMemoryBarrier2 b{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
		b.srcStageMask = src; b.srcAccessMask = srcAccess;
		b.dstStageMask = dst; b.dstAccessMask = dstAccess;
		VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
		dep.memoryBarrierCount = 1;
		dep.pMemoryBarriers = &b;
		vkCmdPipelineBarrier2(cmd, &dep);
	}

	std::string ReplaceAll(std::string s, const std::string& from, const std::string& to) {
		for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size())) s.replace(p, from.size(), to);
		return s;
	}

}
