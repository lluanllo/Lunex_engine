#pragma once

/**
 * @file Image3D.h
 * @brief A 3D image of the scene renderer that compute shaders write and any shader samples: always in
 * the GENERAL layout. Destroyed once the frames in flight are done with it.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

#include <memory>

namespace Lunex::VulkanScene {

	class Image3D {
	public:
		// Null when it cannot be created
		static std::unique_ptr<Image3D> Create(uint32_t width, uint32_t height, uint32_t depth, VkFormat format = VK_FORMAT_R16G16B16A16_SFLOAT);
		~Image3D();
		Image3D(const Image3D&) = delete;
		Image3D& operator=(const Image3D&) = delete;

		VkImage GetImage() const { return m_Image; }
		VkImageView GetView() const { return m_View; }
		uint32_t GetWidth() const { return m_Extent.width; }
		uint32_t GetHeight() const { return m_Extent.height; }
		uint32_t GetDepth() const { return m_Extent.depth; }

		// The first time it is used in a command buffer: into the GENERAL layout (true: its contents are undefined)
		bool Begin(VkCommandBuffer cmd);

	private:
		Image3D() = default;

		VkImage m_Image = VK_NULL_HANDLE;
		VkImageView m_View = VK_NULL_HANDLE;
		Allocation m_Memory;
		VkExtent3D m_Extent{};
		bool m_Fresh = true;
	};

}
