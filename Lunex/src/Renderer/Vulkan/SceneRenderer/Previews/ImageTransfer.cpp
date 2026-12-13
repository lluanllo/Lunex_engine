#include "stpch.h"
#include "ImageTransfer.h"

#include "Renderer/Texture.h"

#include <algorithm>
#include <cstring>

namespace Lunex::VulkanScene {

	void CopyImage(VkCommandBuffer cmd, VulkanTexture2D& src, VulkanTexture2D& dst, uint32_t width, uint32_t height) {
		src.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		dst.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		VkImageCopy region{};
		region.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.extent = { width, height, 1 };
		vkCmdCopyImage(cmd, src.GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
		src.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		dst.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

	Ref<Texture2D> CopyToNewTexture(VulkanTexture2D& src, uint32_t width, uint32_t height) {
		Ref<Texture2D> copy = Texture2D::Create(width, height);
		auto* dst = copy ? dynamic_cast<VulkanTexture2D*>(copy->GetRHITexture()) : nullptr;
		if (!dst || !dst->GetImage()) return nullptr;
		CopyImage(VulkanContext::Get().GetCommandBuffer(), src, *dst, width, height);
		return copy;
	}

	namespace {
		// Copies mip 0 of `source` into a host buffer in this frame (nobody waits for the GPU) and hands the
		// pixels to `done` when the frame is finished. `keepAlive` holds the image until then.
		bool RecordReadback(VulkanTexture2D& source, uint32_t w, uint32_t h, uint32_t bytesPerPixel, std::shared_ptr<void> keepAlive, PixelsReady& done) {
			auto& context = VulkanContext::Get();
			if (!source.GetImage() || !context.IsFrameActive()) return false;
			const size_t bytes = static_cast<size_t>(w) * h * bytesPerPixel;
			VkBufferCreateInfo info{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
			info.size = std::max<VkDeviceSize>(bytes, 4);
			info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
			VkBuffer buffer = VK_NULL_HANDLE;
			if (vkCreateBuffer(context.GetDevice(), &info, nullptr, &buffer) != VK_SUCCESS) return false;
			VkMemoryRequirements req;
			vkGetBufferMemoryRequirements(context.GetDevice(), buffer, &req);
			Allocation memory = context.Allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
			vkBindBufferMemory(context.GetDevice(), buffer, memory.Memory, memory.Offset);
			VkCommandBuffer cmd = context.GetCommandBuffer();
			source.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			VkBufferImageCopy copy{};
			copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
			copy.imageExtent = { w, h, 1 };
			vkCmdCopyImageToBuffer(cmd, source.GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
			source.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			context.DeferDelete([keepAlive = std::move(keepAlive), buffer, memory, w, h, bytes, done = std::move(done)]() mutable {
				std::vector<uint8_t> pixels(bytes);
				std::memcpy(pixels.data(), memory.Mapped, pixels.size());
				vkDestroyBuffer(VulkanContext::Get().GetDevice(), buffer, nullptr);
				VulkanContext::Get().Free(memory);
				done(std::move(pixels), w, h);
			});
			return true;
		}
	}

	void ReadbackWhenReady(const Ref<VulkanTexture2D>& image, uint32_t bytesPerPixel, PixelsReady done) {
		if (!image || !done || !VulkanContext::IsActive()) return;
		RecordReadback(*image, image->GetWidth(), image->GetHeight(), bytesPerPixel, image, done);
	}

	void ReadbackWhenReady(const Ref<Texture2D>& texture, PixelsReady done) {
		if (!texture || !done || !VulkanContext::IsActive()) return;
		if (auto* source = dynamic_cast<VulkanTexture2D*>(texture->GetRHITexture());
			source && RecordReadback(*source, texture->GetWidth(), texture->GetHeight(), 4, texture, done)) return;
		// Deferred deletions run once the frames recorded so far completed: the image is final then
		VulkanContext::Get().DeferDelete([texture, done = std::move(done)] {
			auto* tex = dynamic_cast<VulkanTexture2D*>(texture->GetRHITexture());
			if (!tex) return;
			const uint32_t w = texture->GetWidth(), h = texture->GetHeight();
			std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
			RHI::TextureRegion region;
			region.Width = w;
			region.Height = h;
			tex->GetData(pixels.data(), pixels.size(), region);
			done(std::move(pixels), w, h);
		});
	}

}
