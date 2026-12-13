#include "stpch.h"
#include "RadianceCache.h"

#include "Renderer/Vulkan/PathTracer/Core/TraceUtilities.h"
#include "Renderer/Vulkan/PathTracer/TraceGpuTypes.h"

#include <algorithm>
#include <utility>

namespace Lunex::PathTrace {

	void RadianceCache::Create() {
		for (auto [b, size] : { std::pair<Buf*, VkDeviceSize>{ &m_Keys, 4 }, { &m_Accumulated, 16 }, { &m_Data, 16 } })
			*b = MakeBuffer(size * kCacheEntries, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	}

	void RadianceCache::Reset() {
		m_Clear = true;
		m_RestUntil = 0;
		m_Looked = 0;
		m_RestFor = 900;
	}

	void RadianceCache::Judge(float gain, bool automatic, uint64_t tick) {
		if (++m_Looked <= 40) return;
		m_Gain = m_Looked == 41 ? gain : m_Gain + (gain - m_Gain) * 0.1f;
		if (m_Looked > 80 && m_Gain < 0.0f && automatic) {
			m_RestUntil = tick + m_RestFor;
			m_RestFor = std::min(m_RestFor * 2, 7200u);
			m_Looked = 0;
			m_Clear = true;
		}
		else if (m_Gain > 0.5f) m_RestFor = 900;
	}

	void RadianceCache::ClearIfRequested(VkCommandBuffer cmd) {
		if (!m_Clear) return;
		for (Buf* b : { &m_Keys, &m_Accumulated, &m_Data }) vkCmdFillBuffer(cmd, b->Handle, 0, VK_WHOLE_SIZE, 0);
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
			VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
		m_Clear = false;
	}

}
