#include "stpch.h"
#include "CausticPhotons.h"

#include "Renderer/Vulkan/PathTracer/TraceGpuTypes.h"

#include <algorithm>

namespace Lunex::PathTrace {

	void CausticPhotons::Create() {
		m_Heads = MakeBuffer(kPhotonCells * 8 + 16 + kPhotonCells / 8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		EnsureGpu(m_Photons, 4096);
		m_Params = MakeBuffer(sizeof(glm::vec4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	}

	void CausticPhotons::WriteParams(VkCommandBuffer cmd, const glm::vec4& params) {
		vkCmdUpdateBuffer(cmd, m_Params.Handle, 0, sizeof(params), &params);
	}

	void CausticPhotons::Reserve(uint32_t photons) {
		EnsureGpu(m_Photons, static_cast<VkDeviceSize>(photons) * 64);
	}

	void CausticPhotons::Learn(const std::vector<uint64_t>& ids, const uint32_t* seen) {
		for (size_t i = 0; i < ids.size(); i++) {
			const uint32_t hits = seen[i * 2], able = seen[i * 2 + 1];
			if (auto it = m_Known.find(ids[i]); it != m_Known.end()) it->second.Seen += (std::min(static_cast<float>(hits) / 24.0f, 1.0f) - it->second.Seen) * 0.08f;
			if (hits == 0) continue;
			if (able * 10 < hits) {
				auto it = m_Known.find(ids[i]);
				if (it != m_Known.end() && hits >= 8 && ++it->second.Misses > 8) m_Known.erase(it);
			}
			else { Caster& info = m_Known[ids[i]]; info.IsCaster = true; info.Misses = 0; }
		}
	}

}
