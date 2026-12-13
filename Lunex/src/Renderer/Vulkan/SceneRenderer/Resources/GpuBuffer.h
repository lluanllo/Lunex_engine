#pragma once

/**
 * @file GpuBuffer.h
 * @brief Vulkan buffers of the scene renderer: creation, deferred destruction, one-shot
 * uploads to device memory and host-visible buffers that grow on demand.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

namespace Lunex::VulkanScene {

	struct Buffer {
		VkBuffer Handle = VK_NULL_HANDLE;
		Allocation Memory;
		VkDeviceSize Size = 0;
	};

	Buffer CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props);
	Buffer CreateHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage);   // host visible + coherent, mapped
	// Destroyed once the frames in flight are done with it; `b` is emptied
	void DestroyBuffer(Buffer& b);
	// Device-local copy of `data` (copied by the upload queue)
	Buffer UploadStatic(const void* data, VkDeviceSize size, VkBufferUsageFlags usage);

	// Memory dependency between commands of the frame (buffers, storage images)
	void GpuBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 from, VkAccessFlags2 fromAccess, VkPipelineStageFlags2 to, VkAccessFlags2 toAccess);

	// Geometry buffers are also inputs of the BVH and read by the ray tracing shaders
	VkBufferUsageFlags RayTracingUsage();

	// Host-visible per-frame buffer that grows on demand
	struct DynamicBuffer {
		Buffer Buf;
		void Ensure(VkDeviceSize size, VkBufferUsageFlags usage);
	};

}
