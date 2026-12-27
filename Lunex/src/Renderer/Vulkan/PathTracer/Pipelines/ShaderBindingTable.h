#pragma once

/**
 * @file ShaderBindingTable.h
 * @brief A linked ray tracing pipeline with its shader binding table (in video memory: every hit
 * reads its record) and the region of every ray generation shader, the misses, the hit groups
 * (two per material: radiance, shadow) and the callables (one per material).
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

#include <cstdint>
#include <vector>

namespace Lunex::PathTrace {

	struct PipelineVariant {
		VkPipeline Pipeline = VK_NULL_HANDLE;
		Buf SBT;
		VkStridedDeviceAddressRegionKHR Raygen{}, RaygenCache{}, RaygenCaustics{}, RaygenDirect{}, RaygenReuse{}, RaygenFirst{}, RaygenNext{}, RaygenOpacity{},
			RaygenVisible{}, RaygenRest{}, RaygenChain{}, RaygenJobs{}, RaygenOne{}, RaygenHit{}, RaygenWaveJobs{}, RaygenProbe{}, RaygenAir{}, RaygenReflection{}, Miss{}, Hit{}, Callable{};

		// New table for `pipeline` (base library + a library for each material of `keys`); false when its handles cannot be read
		bool MakeTable(VkPipeline pipeline, const std::vector<uint64_t>& keys);
		// Traces with this pipeline's misses, hits and callables
		void Trace(VkCommandBuffer cmd, const VkStridedDeviceAddressRegionKHR& raygen, uint32_t width, uint32_t height, uint32_t depth) const;
		void TraceIndirect(VkCommandBuffer cmd, const VkStridedDeviceAddressRegionKHR& raygen, VkDeviceAddress arguments) const;
	};

}
