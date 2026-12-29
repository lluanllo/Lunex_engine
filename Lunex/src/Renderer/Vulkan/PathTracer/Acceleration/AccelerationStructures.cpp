#include "stpch.h"
#include "AccelerationStructures.h"

#include "Renderer/Vulkan/PathTracer/Core/RayTracingFunctions.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceUtilities.h"
#include "Resources/Mesh/Mesh.h"
#include "Renderer/Vulkan/GpuVertex.h"

#include <algorithm>

namespace Lunex::PathTrace {

	void AccelerationStructures::Create() {
		VkQueryPoolCreateInfo query{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
		query.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;
		query.queryCount = 512;
		vkCreateQueryPool(VulkanContext::Get().GetDevice(), &query, nullptr, &m_CompactQueries);
		for (int i = 511; i >= 0; i--) m_FreeQueries.push_back(i);
	}

	void AccelerationStructures::BeginFrame(uint64_t tick) {
		m_Tick = tick;
		m_ScratchUsed = 0;
	}

	VkDeviceAddress AccelerationStructures::ScratchFor(VkCommandBuffer cmd, VkDeviceSize size) {
		const VkDeviceSize align = std::max<VkDeviceSize>(VulkanContext::Get().GetAccelerationProperties().minAccelerationStructureScratchOffsetAlignment, 1);
		const VkDeviceSize aligned = (size + align - 1) & ~(align - 1);
		if (m_ScratchUsed + aligned + align > m_Scratch.Size) {
			if (m_ScratchUsed > 0)
				MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR,
					VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
			m_ScratchUsed = 0;
			if (aligned + align > m_Scratch.Size) {
				Drop(m_Scratch);
				m_Scratch = MakeBuffer(std::max<VkDeviceSize>(aligned + align, 32ull << 20), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			}
		}
		const VkDeviceAddress start = (m_Scratch.Address + m_ScratchUsed + align - 1) & ~(align - 1);
		m_ScratchUsed = start - m_Scratch.Address + aligned;
		return start;
	}

	void AccelerationStructures::DropBlas(Blas& b) {
		if (b.Query >= 0) { m_FreeQueries.push_back(b.Query); b.Query = -1; }
		if (!b.AS) return;
		const VkAccelerationStructureKHR as = b.AS;
		const VkDevice dev = VulkanContext::Get().GetDevice();
		VulkanContext::Get().DeferDelete([dev, as] { Ext.DestroyAS(dev, as, nullptr); });
		m_BlasBytes -= b.Storage.Size;
		Drop(b.Storage);
		if (b.Omm) { const VkMicromapEXT old = b.Omm; VulkanContext::Get().DeferDelete([dev, old] { Ext.DestroyMicromap(dev, old, nullptr); }); }
		Drop(b.OmmStorage);
		Drop(b.OmmIndices);
		const uint64_t used = b.LastUsed, mesh = b.Mesh;
		const Buf vertices = b.Vertices, indices = b.Indices;
		const bool refined = b.Refined;
		b = {};
		b.LastUsed = used;
		b.Mesh = mesh;
		b.Vertices = vertices;
		b.Indices = indices;
		b.Refined = refined;
	}

	void AccelerationStructures::Replace(Blas& target, const Blas& made) {
		DropBlas(target);
		const uint64_t mesh = target.Mesh;
		target = made;
		target.Mesh = mesh;
		m_BlasBytes += made.Storage.Size;
		m_Generation++;
	}

	void AccelerationStructures::BuildMesh(VkCommandBuffer cmd, Blas& blas, VkBuffer vertices, VkBuffer indices, uint32_t vertexCount, uint32_t indexCount, bool dynamic, bool update, uint32_t firstIndex) {
		VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
		geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
		geometry.flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;   // opaque or not: per instance
		auto& tri = geometry.geometry.triangles;
		tri = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR };
		tri.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
		tri.vertexData.deviceAddress = AddressOf(vertices);
		tri.vertexStride = sizeof(GpuVertex);
		tri.maxVertex = vertexCount - 1;
		tri.indexType = VK_INDEX_TYPE_UINT32;
		tri.indexData.deviceAddress = AddressOf(indices);
		Build(cmd, blas, geometry, indexCount / 3, firstIndex * static_cast<uint32_t>(sizeof(uint32_t)), dynamic, update);
	}

	const Blas& AccelerationStructures::UnitBox(VkCommandBuffer cmd) {
		constexpr uint64_t kKey = 0xB0Cull;
		Blas& box = m_Meshes[kKey];
		box.LastUsed = m_Tick;
		if (box.AS) return box;
		if (!box.Vertices.Handle) {
			const VkAabbPositionsKHR bounds{ -0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f };
			box.Vertices = Upload(&bounds, sizeof(bounds), VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);
		}
		VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
		geometry.geometryType = VK_GEOMETRY_TYPE_AABBS_KHR;
		geometry.geometry.aabbs = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR };
		geometry.geometry.aabbs.data.deviceAddress = box.Vertices.Address;
		geometry.geometry.aabbs.stride = sizeof(VkAabbPositionsKHR);
		Build(cmd, box, geometry, 1, 0, false, false);
		return box;
	}

	void AccelerationStructures::Build(VkCommandBuffer cmd, Blas& blas, const VkAccelerationStructureGeometryKHR& geometry, uint32_t triangles, uint32_t offset, bool dynamic, bool update) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		VkAccelerationStructureBuildGeometryInfoKHR info{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		info.flags = dynamic ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR
			: VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
		info.geometryCount = 1;
		info.pGeometries = &geometry;

		// (who calls decides when updates have degraded it too much, see SkinnedMesh::Debt)
		update = update && blas.AS && blas.Triangles == triangles;
		VkDeviceSize scratch = 0;
		if (update) {
			info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
			info.srcAccelerationStructure = blas.AS;
			scratch = blas.UpdateScratch;
			blas.Updates++;
		}
		else {
			VkAccelerationStructureBuildSizesInfoKHR sizes{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
			Ext.BuildSizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &triangles, &sizes);
			if (!blas.AS || blas.Storage.Size < sizes.accelerationStructureSize || blas.Triangles != triangles) {
				DropBlas(blas);
				blas.Storage = MakeBuffer(sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				m_BlasBytes += blas.Storage.Size;
				VkAccelerationStructureCreateInfoKHR create{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
				create.buffer = blas.Storage.Handle;
				create.size = sizes.accelerationStructureSize;
				create.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
				Ext.CreateAS(dev, &create, nullptr, &blas.AS);
				VkAccelerationStructureDeviceAddressInfoKHR ai{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
				ai.accelerationStructure = blas.AS;
				blas.Address = Ext.ASAddress(dev, &ai);
			}
			info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
			scratch = sizes.buildScratchSize;
			blas.UpdateScratch = sizes.updateScratchSize;
			blas.Updates = 0;
			blas.Triangles = triangles;
		}
		info.dstAccelerationStructure = blas.AS;
		info.scratchData.deviceAddress = ScratchFor(cmd, scratch);
		VkAccelerationStructureBuildRangeInfoKHR range{ triangles, offset, 0, 0 };
		const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
		Ext.CmdBuild(cmd, 1, &info, &ranges);
		blas.Built = m_Tick;
		m_Generation++;
	}

	void AccelerationStructures::QueryCompactedSizes(VkCommandBuffer cmd, const std::vector<Blas*>& fresh) {
		if (fresh.empty()) return;
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
			VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
		for (Blas* b : fresh) {
			if (m_FreeQueries.empty()) break;
			b->Query = m_FreeQueries.back();
			m_FreeQueries.pop_back();
			b->QueryFrame = VulkanContext::Get().GetFrameNumber();
			vkCmdResetQueryPool(cmd, m_CompactQueries, static_cast<uint32_t>(b->Query), 1);
			Ext.CmdWriteProperties(cmd, 1, &b->AS, VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, m_CompactQueries, static_cast<uint32_t>(b->Query));
		}
	}

	void AccelerationStructures::Compact(VkCommandBuffer cmd) {
		auto& ctx = VulkanContext::Get();
		const VkDevice dev = ctx.GetDevice();
		int copies = 0;
		for (auto& [key, b] : m_Meshes) {
			if (b.Query < 0 || ctx.GetFrameNumber() < b.QueryFrame + kFramesInFlight + 1 || copies >= 32) continue;
			VkDeviceSize size = 0;
			if (vkGetQueryPoolResults(dev, m_CompactQueries, static_cast<uint32_t>(b.Query), 1, sizeof(size), &size, sizeof(size), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) continue;
			m_FreeQueries.push_back(b.Query);
			b.Query = -1;
			if (size == 0 || size >= b.Storage.Size) continue;
			Buf storage = MakeBuffer(size, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			VkAccelerationStructureCreateInfoKHR create{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
			create.buffer = storage.Handle;
			create.size = size;
			create.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
			VkAccelerationStructureKHR as = VK_NULL_HANDLE;
			Ext.CreateAS(dev, &create, nullptr, &as);
			VkCopyAccelerationStructureInfoKHR copy{ VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR };
			copy.src = b.AS;
			copy.dst = as;
			copy.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
			Ext.CmdCopyAS(cmd, &copy);
			const VkAccelerationStructureKHR old = b.AS;
			ctx.DeferDelete([dev, old] { Ext.DestroyAS(dev, old, nullptr); });
			m_BlasBytes += storage.Size;
			m_BlasBytes -= b.Storage.Size;
			Drop(b.Storage);
			b.Storage = storage;
			b.AS = as;
			VkAccelerationStructureDeviceAddressInfoKHR ai{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
			ai.accelerationStructure = as;
			b.Address = Ext.ASAddress(dev, &ai);
			m_Generation++;
			copies++;
		}
	}

	void AccelerationStructures::Forget(const std::vector<uint64_t>& meshes) {
		for (auto it = m_Meshes.begin(); it != m_Meshes.end();) {
			if (it->second.Mesh && std::find(meshes.begin(), meshes.end(), it->second.Mesh) != meshes.end()) {
				DropBlas(it->second); Drop(it->second.Vertices); Drop(it->second.Indices);
				it = m_Meshes.erase(it);
				m_Generation++;
			}
			else ++it;
		}
	}

	void AccelerationStructures::Purge(uint64_t tick) {
		for (auto it = m_Meshes.begin(); it != m_Meshes.end();) {
			if (tick - it->second.LastUsed > 600) { DropBlas(it->second); Drop(it->second.Vertices); Drop(it->second.Indices); it = m_Meshes.erase(it); }
			else ++it;
		}
		for (auto it = m_Skins.begin(); it != m_Skins.end();) {
			if (tick - it->second.Bvh.LastUsed > 300) {
				DropBlas(it->second.Bvh);
				Drop(it->second.Vertices[0]);
				Drop(it->second.Vertices[1]);
				it = m_Skins.erase(it);
			}
			else ++it;
		}
	}

}
