#include "stpch.h"
#include "SplitPathBuffers.h"

namespace Lunex::PathTrace {

	void SplitPathBuffers::Create() {
		m_Queue = MakeBuffer(256, kQueueUsage, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		EnsureGpu(m_Records, 4096);
		EnsureGpu(m_Visible, 4096);
	}

	void SplitPathBuffers::Fit(Buf& b, VkDeviceSize size, VkBufferUsageFlags usage) {
		const uint64_t frame = VulkanContext::Get().GetFrameNumber();
		if (b.Size >= size && b.Size <= size * 2) m_SmallFrame = frame;
		if (b.Size >= size && frame - m_SmallFrame < 300) return;
		Drop(b);
		b = MakeBuffer(size, usage, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	}

}
