#include "stpch.h"
#include "Image3D.h"

namespace Lunex::VulkanScene {

	std::unique_ptr<Image3D> Image3D::Create(uint32_t width, uint32_t height, uint32_t depth, VkFormat format) {
		auto& ctx = VulkanContext::Get();
		const VkDevice dev = ctx.GetDevice();
		std::unique_ptr<Image3D> image(new Image3D());
		VkImageCreateInfo info{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
		info.imageType = VK_IMAGE_TYPE_3D;
		info.format = format;
		info.extent = image->m_Extent = { width, height, depth };
		info.mipLevels = 1;
		info.arrayLayers = 1;
		info.samples = VK_SAMPLE_COUNT_1_BIT;
		info.tiling = VK_IMAGE_TILING_OPTIMAL;
		info.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		if (vkCreateImage(dev, &info, nullptr, &image->m_Image) != VK_SUCCESS) return nullptr;
		VkMemoryRequirements req;
		vkGetImageMemoryRequirements(dev, image->m_Image, &req);
		image->m_Memory = ctx.Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, MemoryUse::Targets);
		if (!image->m_Memory.IsValid()) return nullptr;   // (its destructor lets go of the image)
		vkBindImageMemory(dev, image->m_Image, image->m_Memory.Memory, image->m_Memory.Offset);
		VkImageViewCreateInfo view{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		view.image = image->m_Image;
		view.viewType = VK_IMAGE_VIEW_TYPE_3D;
		view.format = format;
		view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
		if (vkCreateImageView(dev, &view, nullptr, &image->m_View) != VK_SUCCESS) return nullptr;
		return image;
	}

	Image3D::~Image3D() {
		if (!m_Image) return;
		auto& ctx = VulkanContext::Get();
		ctx.DeferDelete([dev = ctx.GetDevice(), image = m_Image, view = m_View, memory = m_Memory] {
			vkDestroyImageView(dev, view, nullptr);
			vkDestroyImage(dev, image, nullptr);
			VulkanContext::Get().Free(memory);
		});
	}

	bool Image3D::Begin(VkCommandBuffer cmd) {
		if (!m_Fresh) return false;
		m_Fresh = false;
		VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
		b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
		b.srcAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
		b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
		b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
		b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
		b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		b.image = m_Image;
		b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
		VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
		dep.imageMemoryBarrierCount = 1;
		dep.pImageMemoryBarriers = &b;
		vkCmdPipelineBarrier2(cmd, &dep);
		return true;
	}

}
