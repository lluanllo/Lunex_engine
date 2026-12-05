#pragma once

/**
 * @file SplitPathBuffers.h
 * @brief Buffers of the split paths (wavefront): records of the paths that go on, the queue
 * (counters, lists and the arguments of the indirect passes) and the visible surfaces. They are
 * big: never more than needed, and given back when much less is (a smaller image, fewer samples).
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

namespace Lunex::PathTrace {

	class SplitPathBuffers {
	public:
		static constexpr VkBufferUsageFlags kQueueUsage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;

		void Create();
		// Sizes of this frame (bytes)
		void FitRecords(VkDeviceSize size) { Fit(m_Records, size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT); }
		void FitVisible(VkDeviceSize size) { Fit(m_Visible, size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT); }
		void FitQueue(VkDeviceSize size) { Fit(m_Queue, size, kQueueUsage); }

		const Buf& GetRecords() const { return m_Records; }
		const Buf& GetQueue() const { return m_Queue; }
		const Buf& GetVisible() const { return m_Visible; }
		uint64_t GetBytes() const { return m_Records.Size + m_Queue.Size + m_Visible.Size; }

	private:
		void Fit(Buf& b, VkDeviceSize size, VkBufferUsageFlags usage);

		Buf m_Records, m_Queue, m_Visible;
		uint64_t m_SmallFrame = 0;   // last frame when they were not much bigger than needed
	};

}
