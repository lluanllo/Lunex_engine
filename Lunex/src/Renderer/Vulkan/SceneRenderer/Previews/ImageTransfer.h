#pragma once

/**
 * @file ImageTransfer.h
 * @brief Copies of rendered images recorded into the current frame: into another texture, into
 * a new texture, or back to the CPU once the GPU finished the frame.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <functional>
#include <vector>

namespace Lunex {
	class Texture2D;
}

namespace Lunex::VulkanScene {

	using PixelsReady = std::function<void(std::vector<uint8_t>&&, uint32_t, uint32_t)>;

	// Top-left `width` x `height` of src into dst; both left readable by shaders
	void CopyImage(VkCommandBuffer cmd, VulkanTexture2D& src, VulkanTexture2D& dst, uint32_t width, uint32_t height);
	// New RGBA8 texture with that part of src (null when it cannot be created)
	Ref<Texture2D> CopyToNewTexture(VulkanTexture2D& src, uint32_t width, uint32_t height);
	// RGBA8 pixels of `texture` (rows bottom-up), delivered once the GPU finished this frame
	void ReadbackWhenReady(const Ref<Texture2D>& texture, PixelsReady done);
	// Mip 0 of `image`, `bytesPerPixel` each (rows as the image stores them), delivered once the GPU finished
	// this frame. Nothing when no frame is being recorded.
	void ReadbackWhenReady(const Ref<VulkanTexture2D>& image, uint32_t bytesPerPixel, PixelsReady done);

}
