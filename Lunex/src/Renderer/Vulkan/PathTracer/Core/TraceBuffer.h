#pragma once

/**
 * @file TraceBuffer.h
 * @brief Buffers of the path tracer: every one has a device address (the shaders read most data
 * through pointers), 256-byte aligned memory, deferred destruction and on-demand growth.
 */

#include "RHI/Vulkan/VulkanContext.h"

namespace Lunex::PathTrace {

	using namespace RHI::Vk;

	struct Buf {
		VkBuffer Handle = VK_NULL_HANDLE;
		Allocation Memory;
		VkDeviceSize Size = 0;
		VkDeviceAddress Address = 0;
	};

	constexpr VkMemoryPropertyFlags kHost = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

	VkDeviceAddress AddressOf(VkBuffer buffer);
	Buf MakeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props);
	// Destroyed once the frames in flight are done with it; `b` is emptied
	void Drop(Buf& b);
	// Device-local copy of `data` (copied by the upload queue)
	Buf Upload(const void* data, VkDeviceSize size, VkBufferUsageFlags usage);
	// Device-local storage buffer of at least `size` bytes (grows by half again)
	void EnsureGpu(Buf& b, VkDeviceSize size);
	// Host-visible, mapped buffer of at least `size` bytes (grows by half again)
	void EnsureHost(Buf& b, VkDeviceSize size, VkBufferUsageFlags usage);

}
