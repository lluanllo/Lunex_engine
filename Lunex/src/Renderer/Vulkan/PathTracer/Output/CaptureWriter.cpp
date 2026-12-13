#include "stpch.h"
#include "CaptureWriter.h"

#include <fstream>

namespace Lunex::PathTrace {

	void CaptureWriter::Capture(VkCommandBuffer cmd, VulkanTexture2D& image, uint32_t OW, uint32_t OH, const std::string& path) {
		Buf read = MakeBuffer(static_cast<VkDeviceSize>(OW) * OH * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT, kHost);
		image.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		VkBufferImageCopy region{};
		region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.imageExtent = { OW, OH, 1 };
		vkCmdCopyImageToBuffer(cmd, image.GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read.Handle, 1, &region);
		// (the writer lives as long as the path tracer: the whole process)
		VulkanContext::Get().DeferDelete([this, read, OW, OH, path]() mutable {
			m_Jobs.push_back(std::make_unique<Job>());
			Job* job = m_Jobs.back().get();
			job->Buffer = read;
			job->Writer = std::thread([job, OW, OH, path] {
				std::ofstream out(path, std::ios::binary);
				out.write("PTIM", 4);
				out.write(reinterpret_cast<const char*>(&OW), 4);
				out.write(reinterpret_cast<const char*>(&OH), 4);
				out.write(static_cast<const char*>(job->Buffer.Memory.Mapped), static_cast<std::streamsize>(OW) * OH * 8);
				out.close();
				job->Done = true;
			});
		});
	}

	void CaptureWriter::Finish(bool wait) {
		std::erase_if(m_Jobs, [wait](auto& job) {
			if (!wait && !job->Done) return false;
			job->Writer.join();
			vkDestroyBuffer(VulkanContext::Get().GetDevice(), job->Buffer.Handle, nullptr);
			VulkanContext::Get().Free(job->Buffer.Memory);
			return true;
		});
	}

}
