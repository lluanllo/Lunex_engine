#include "stpch.h"
#include "OpacityMicromapBaker.h"

#include "Renderer/Vulkan/PathTracer/Core/RayTracingFunctions.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceUtilities.h"
#include "Renderer/Vulkan/PathTracer/Pipelines/ShaderBindingTable.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Resources/Mesh/Mesh.h"
#include "Renderer/Vulkan/GpuVertex.h"
#include "Log/Log.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace Lunex::PathTrace {

	void PrepareMicromapBake(MicromapBake& baking, bool traced) {
		if (!baking.Target) return;
		const auto& sv = baking.Item->Source->GetVertices();
		const auto& si = baking.Item->Source->GetIndices();
		const uint32_t count = static_cast<uint32_t>(si.size() / 3);
		// Triangles with the same UVs share theirs
		std::unordered_map<uint64_t, uint32_t> seen;
		std::vector<uint32_t> index(count), prims(4);
		for (uint32_t t = 0; t < count; t++) {
			uint64_t h = kHashSeed;
			for (int k = 0; k < 3; k++) h = Hash(h, sv[si[t * 3 + k]].TexCoords);
			const auto it = seen.emplace(h, static_cast<uint32_t>(prims.size() - 4));
			if (it.second) prims.push_back(t);
			index[t] = it.first->second;
		}
		baking.Unique = static_cast<uint32_t>(prims.size() - 4);
		baking.Count = count;
		baking.Level = baking.Unique <= 64 ? 6 : baking.Unique <= 512 ? 5 : baking.Unique <= 8192 ? 4 : baking.Unique <= 65536 ? 3 : 0;
		if (baking.Level == 0 || !traced) {
			if (baking.Level == 0) baking.Target->OmmState = -1;
			baking.Target = nullptr;
			return;
		}
		prims[0] = baking.Instance; prims[1] = baking.Level; prims[2] = baking.Item->Graph->Forward ? 1u : 0u; prims[3] = 0;
		const uint32_t bytes = std::max((1u << (2 * baking.Level)) / 4u, 4u);
		std::vector<VkMicromapTriangleEXT> tris(baking.Unique);
		for (uint32_t t = 0; t < baking.Unique; t++) tris[t] = { t * bytes, static_cast<uint16_t>(baking.Level), static_cast<uint16_t>(VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT) };
		baking.Params = Upload(prims.data(), prims.size() * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		baking.Triangles = Upload(tris.data(), tris.size() * sizeof(VkMicromapTriangleEXT), VK_BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT_EXT);
		baking.Data = MakeBuffer(static_cast<VkDeviceSize>(baking.Unique) * bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT_EXT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		Drop(baking.Target->OmmIndices);
		baking.Target->OmmIndices = Upload(index.data(), index.size() * 4, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);
	}

	bool BakeMicromap(VkCommandBuffer cmd, const PipelineVariant& a, VkPipelineLayout layout, const VkDescriptorSet sets[2], MicromapBake& baking, AccelerationStructures& structures) {
		if (!baking.Target) return false;
		const VkDevice dev = VulkanContext::Get().GetDevice();
		const PathTraceItem* item = baking.Item;
		Blas* bake = baking.Target;
		const VkPipelineStageFlags2 rt = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, mm = VK_PIPELINE_STAGE_2_MICROMAP_BUILD_BIT_EXT, as = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;

		// ---- Opacity of every micro-triangle ----
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, a.Pipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, layout, 0, 2, sets, 0, nullptr);
		vkCmdFillBuffer(cmd, baking.Data.Handle, 0, VK_WHOLE_SIZE, 0);
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, rt, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
		a.Trace(cmd, a.RaygenOpacity, 1u << (2 * baking.Level), baking.Unique, 1);
		MemoryBarrier(cmd, rt, VK_ACCESS_2_SHADER_WRITE_BIT, mm, VK_ACCESS_2_SHADER_READ_BIT);

		// ---- Micromap ----
		VkMicromapUsageEXT made{ baking.Unique, baking.Level, VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT };
		VkMicromapBuildInfoEXT build{ VK_STRUCTURE_TYPE_MICROMAP_BUILD_INFO_EXT };
		build.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
		build.flags = VK_BUILD_MICROMAP_PREFER_FAST_TRACE_BIT_EXT;
		build.mode = VK_BUILD_MICROMAP_MODE_BUILD_EXT;
		build.usageCountsCount = 1;
		build.pUsageCounts = &made;
		VkMicromapBuildSizesInfoEXT need{ VK_STRUCTURE_TYPE_MICROMAP_BUILD_SIZES_INFO_EXT };
		Ext.MicromapSizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &need);
		Buf storage = MakeBuffer(need.micromapSize, VK_BUFFER_USAGE_MICROMAP_STORAGE_BIT_EXT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		VkMicromapCreateInfoEXT create{ VK_STRUCTURE_TYPE_MICROMAP_CREATE_INFO_EXT };
		create.buffer = storage.Handle;
		create.size = need.micromapSize;
		create.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
		VkMicromapEXT micromap = VK_NULL_HANDLE;
		Ext.CreateMicromap(dev, &create, nullptr, &micromap);
		Buf scratch = MakeBuffer(need.buildScratchSize + 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		build.dstMicromap = micromap;
		build.data.deviceAddress = baking.Data.Address;
		build.triangleArray.deviceAddress = baking.Triangles.Address;
		build.triangleArrayStride = sizeof(VkMicromapTriangleEXT);
		build.scratchData.deviceAddress = (scratch.Address + 255) & ~255ull;
		Ext.CmdBuildMicromaps(cmd, 1, &build);
		MemoryBarrier(cmd, mm, VK_ACCESS_2_MICROMAP_WRITE_BIT_EXT, as, VK_ACCESS_2_MICROMAP_READ_BIT_EXT);

		// ---- The same triangles with it ----
		VkMicromapUsageEXT used{ baking.Count, baking.Level, VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT };
		VkAccelerationStructureTrianglesOpacityMicromapEXT opacity{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_TRIANGLES_OPACITY_MICROMAP_EXT };
		opacity.indexType = VK_INDEX_TYPE_UINT32;
		opacity.indexBuffer.deviceAddress = bake->OmmIndices.Address;
		opacity.indexStride = 4;
		opacity.usageCountsCount = 1;
		opacity.pUsageCounts = &used;
		opacity.micromap = micromap;
		VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
		geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
		geometry.flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
		auto& tri = geometry.geometry.triangles;
		tri = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR };
		tri.pNext = &opacity;
		tri.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
		tri.vertexData.deviceAddress = AddressOf(item->Vertices);
		tri.vertexStride = sizeof(GpuVertex);
		tri.maxVertex = item->VertexCount - 1;
		tri.indexType = VK_INDEX_TYPE_UINT32;
		tri.indexData.deviceAddress = AddressOf(item->Indices);
		VkAccelerationStructureBuildGeometryInfoKHR info{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
		info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		info.geometryCount = 1;
		info.pGeometries = &geometry;
		VkAccelerationStructureBuildSizesInfoKHR sizes{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
		Ext.BuildSizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &baking.Count, &sizes);
		Blas withMap;
		withMap.Storage = MakeBuffer(sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		VkAccelerationStructureCreateInfoKHR ci{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
		ci.buffer = withMap.Storage.Handle;
		ci.size = sizes.accelerationStructureSize;
		ci.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		Ext.CreateAS(dev, &ci, nullptr, &withMap.AS);
		VkAccelerationStructureDeviceAddressInfoKHR ai{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
		ai.accelerationStructure = withMap.AS;
		withMap.Address = Ext.ASAddress(dev, &ai);
		Buf scratch2 = MakeBuffer(sizes.buildScratchSize + 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		info.dstAccelerationStructure = withMap.AS;
		info.scratchData.deviceAddress = (scratch2.Address + 255) & ~255ull;
		VkAccelerationStructureBuildRangeInfoKHR range{ baking.Count, 0, 0, 0 };
		const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
		Ext.CmdBuild(cmd, 1, &info, &ranges);
		MemoryBarrier(cmd, as, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, as | rt | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);

		// It takes the place of the plain one from the next frame on
		withMap.LastUsed = bake->LastUsed;
		withMap.FirstUsed = bake->FirstUsed;
		withMap.Triangles = baking.Count;
		withMap.Refined = bake->Refined;
		withMap.OmmIndices = bake->OmmIndices;
		withMap.Omm = micromap;
		withMap.OmmStorage = storage;
		withMap.OmmState = 2;
		bake->OmmIndices = {};
		structures.Replace(*bake, withMap);
		Drop(scratch);
		Drop(scratch2);
		Drop(baking.Data);
		Drop(baking.Params);
		Drop(baking.Triangles);
		LNX_LOG_INFO("Path tracer: opacity micromap of {0} triangles ({1} different, level {2}, {3} KB)", baking.Count, baking.Unique, baking.Level, storage.Size / 1024);
		return true;
	}

}
