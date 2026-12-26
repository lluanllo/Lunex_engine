#include "stpch.h"
#include "GpuBuffer.h"

#include <algorithm>
#include <cstring>

namespace Lunex::VulkanScene {

	Buffer CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props) {
		auto& ctx = VulkanContext::Get();
		Buffer b;
		VkBufferCreateInfo info{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
		info.size = size;
		info.usage = usage;
		vkCreateBuffer(ctx.GetDevice(), &info, nullptr, &b.Handle);
		VkMemoryRequirements req;
		vkGetBufferMemoryRequirements(ctx.GetDevice(), b.Handle, &req);
		b.Memory = ctx.Allocate(req, props, usage & (VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT) ? MemoryUse::Geometry : MemoryUse::Buffers);
		if (b.Memory.IsValid()) vkBindBufferMemory(ctx.GetDevice(), b.Handle, b.Memory.Memory, b.Memory.Offset);
		b.Size = size;
		return b;
	}

	Buffer CreateHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage) {
		return CreateBuffer(size, usage, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
	}

	void DestroyBuffer(Buffer& b) {
		if (!b.Handle) return;
		auto& ctx = VulkanContext::Get();
		const VkBuffer h = b.Handle;
		const Allocation m = b.Memory;
		const VkDevice dev = ctx.GetDevice();
		ctx.DeferDelete([dev, h, m] { vkDestroyBuffer(dev, h, nullptr); VulkanContext::Get().Free(m); });
		b = {};
	}

	Buffer UploadStatic(const void* data, VkDeviceSize size, VkBufferUsageFlags usage) {
		auto& ctx = VulkanContext::Get();
		Buffer staging = CreateHostBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		std::memcpy(staging.Memory.Mapped, data, size);
		Buffer gpu = CreateBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		ctx.QueueUpload([&](VkCommandBuffer cmd) {
			VkBufferCopy copy{ 0, 0, size };
			vkCmdCopyBuffer(cmd, staging.Handle, gpu.Handle, 1, &copy);
		}, [dev = ctx.GetDevice(), h = staging.Handle, m = staging.Memory] { vkDestroyBuffer(dev, h, nullptr); VulkanContext::Get().Free(m); }, size);
		return gpu;
	}

	VkBufferUsageFlags RayTracingUsage() {
		return VulkanContext::Get().HasRayTracing() ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
			VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR : 0;
	}

	void GpuBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 from, VkAccessFlags2 fromAccess, VkPipelineStageFlags2 to, VkAccessFlags2 toAccess) {
		VkMemoryBarrier2 b{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
		b.srcStageMask = from;
		b.srcAccessMask = fromAccess;
		b.dstStageMask = to;
		b.dstAccessMask = toAccess;
		VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
		dep.memoryBarrierCount = 1;
		dep.pMemoryBarriers = &b;
		vkCmdPipelineBarrier2(cmd, &dep);
	}

	void DynamicBuffer::Ensure(VkDeviceSize size, VkBufferUsageFlags usage) {
		if (Buf.Size >= size && Buf.Handle) return;
		DestroyBuffer(Buf);
		Buf = CreateHostBuffer(std::max<VkDeviceSize>(size, 4096) * 3 / 2, usage);
	}

}
