#include "stpch.h"
#include "TopLevelStructure.h"

#include "Renderer/Vulkan/PathTracer/Core/RayTracingFunctions.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceUtilities.h"

#include <algorithm>
#include <cstring>

namespace Lunex::PathTrace {

	bool TopLevelStructure::Build(VkCommandBuffer cmd, const std::vector<VkAccelerationStructureInstanceKHR>& tlas, uint64_t generation, bool skipStill) {
		auto& ctx = VulkanContext::Get();
		const VkDevice dev = ctx.GetDevice();
		const uint32_t count = static_cast<uint32_t>(tlas.size());
		EnsureHost(Instances, std::max<size_t>(tlas.size(), 1) * sizeof(VkAccelerationStructureInstanceKHR), VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);
		if (!tlas.empty()) std::memcpy(Instances.Memory.Mapped, tlas.data(), tlas.size() * sizeof(VkAccelerationStructureInstanceKHR));

		VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
		geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
		geometry.geometry.instances = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR };
		geometry.geometry.instances.data.deviceAddress = Instances.Address;
		VkAccelerationStructureBuildGeometryInfoKHR info{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
		info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
		info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		info.geometryCount = 1;
		info.pGeometries = &geometry;
		if (!Handle || Capacity < count) {
			const uint32_t capacity = std::max(64u, count * 3 / 2);
			VkAccelerationStructureBuildSizesInfoKHR sizes{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
			Ext.BuildSizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &capacity, &sizes);
			if (Handle) { const VkAccelerationStructureKHR old = Handle; ctx.DeferDelete([dev, old] { Ext.DestroyAS(dev, old, nullptr); }); }
			Drop(Storage);
			Drop(Scratch);
			Storage = MakeBuffer(sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			Scratch = MakeBuffer(sizes.buildScratchSize + 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			VkAccelerationStructureCreateInfoKHR create{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
			create.buffer = Storage.Handle;
			create.size = sizes.accelerationStructureSize;
			create.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
			Ext.CreateAS(dev, &create, nullptr, &Handle);
			Capacity = capacity;
			Hash = 0;
		}
		// Nothing in it changed: the one of this slot is still good
		uint64_t hash = PathTrace::Hash(kHashSeed, count);
		if (!tlas.empty()) hash = PathTrace::Hash(hash, tlas.data(), tlas.size() * sizeof(VkAccelerationStructureInstanceKHR));
		const bool same = skipStill && Hash == hash && Generation == generation;
		Hash = hash;
		Generation = generation;
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
			VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
		info.dstAccelerationStructure = Handle;
		const VkDeviceSize align = std::max<VkDeviceSize>(ctx.GetAccelerationProperties().minAccelerationStructureScratchOffsetAlignment, 1);
		info.scratchData.deviceAddress = (Scratch.Address + align - 1) & ~(align - 1);
		VkAccelerationStructureBuildRangeInfoKHR range{ count, 0, 0, 0 };
		const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
		if (!same) Ext.CmdBuild(cmd, 1, &info, &ranges);
		return same;
	}

}
