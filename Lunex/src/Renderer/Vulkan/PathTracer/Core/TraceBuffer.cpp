#include "stpch.h"
#include "TraceBuffer.h"

#include <algorithm>
#include <cstring>

namespace Lunex::PathTrace {

	VkDeviceAddress AddressOf(VkBuffer b) {
		VkBufferDeviceAddressInfo info{ VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
		info.buffer = b;
		return vkGetBufferDeviceAddress(VulkanContext::Get().GetDevice(), &info);
	}

	Buf MakeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props) {
		auto& ctx = VulkanContext::Get();
		Buf b;
		VkBufferCreateInfo info{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
		info.size = std::max<VkDeviceSize>(size, 16);
		info.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
		vkCreateBuffer(ctx.GetDevice(), &info, nullptr, &b.Handle);
		VkMemoryRequirements req;
		vkGetBufferMemoryRequirements(ctx.GetDevice(), b.Handle, &req);
		req.alignment = std::max<VkDeviceSize>(req.alignment, 256);
		b.Memory = ctx.Allocate(req, props, usage & VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR ? MemoryUse::RayStructures : MemoryUse::Buffers);
		vkBindBufferMemory(ctx.GetDevice(), b.Handle, b.Memory.Memory, b.Memory.Offset);
		b.Size = info.size;
		b.Address = AddressOf(b.Handle);
		return b;
	}

	void Drop(Buf& b) {
		if (!b.Handle) return;
		const VkBuffer h = b.Handle;
		const Allocation m = b.Memory;
		const VkDevice dev = VulkanContext::Get().GetDevice();
		VulkanContext::Get().DeferDelete([dev, h, m] { vkDestroyBuffer(dev, h, nullptr); VulkanContext::Get().Free(m); });
		b = {};
	}

	Buf Upload(const void* data, VkDeviceSize size, VkBufferUsageFlags usage) {
		auto& ctx = VulkanContext::Get();
		Buf staging = MakeBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, kHost);
		std::memcpy(staging.Memory.Mapped, data, size);
		Buf gpu = MakeBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		ctx.QueueUpload([&](VkCommandBuffer cmd) {
			VkBufferCopy copy{ 0, 0, size };
			vkCmdCopyBuffer(cmd, staging.Handle, gpu.Handle, 1, &copy);
		}, [dev = ctx.GetDevice(), h = staging.Handle, m = staging.Memory] { vkDestroyBuffer(dev, h, nullptr); VulkanContext::Get().Free(m); }, size);
		return gpu;
	}

	void EnsureGpu(Buf& b, VkDeviceSize size) {
		if (b.Handle && b.Size >= size) return;
		Drop(b);
		b = MakeBuffer(std::max<VkDeviceSize>(size, 4096) * 3 / 2, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	}

	void EnsureHost(Buf& b, VkDeviceSize size, VkBufferUsageFlags usage) {
		if (b.Handle && b.Size >= size) return;
		Drop(b);
		b = MakeBuffer(std::max<VkDeviceSize>(size, 4096) * 3 / 2, usage, kHost);
	}

}
