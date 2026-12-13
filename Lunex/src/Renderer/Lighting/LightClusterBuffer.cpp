#include "stpch.h"
#include "LightClusterBuffer.h"

#include "Renderer/StorageBuffer.h"

#include <algorithm>
#include <cstring>

namespace Lunex {

	void LightClusterBuffer::Upload(const std::vector<LightReach>& lights, const glm::mat4& view, const glm::mat4& projection) {
		const LightClusters clusters = BuildLightClusters(lights, view, projection);
		Header header;
		header.ViewProjection = projection * view;
		header.View = view;
		header.Grid = clusters.Grid;
		header.Depth = clusters.Depth;
		Write(header, clusters.Data);
	}

	void LightClusterBuffer::Disable() {
		Write(Header{}, {});
	}

	void LightClusterBuffer::Write(const Header& header, const std::vector<uint32_t>& data) {
		const uint32_t size = static_cast<uint32_t>(sizeof(Header) + std::max<size_t>(data.size(), 2) * sizeof(uint32_t));
		if (!m_Buffer || size > m_Capacity) {
			m_Capacity = std::max(size * 3 / 2, 64u * 1024u);
			m_Buffer = StorageBuffer::Create(m_Capacity, kBinding);   // binds itself to kBinding
		}
		m_Staging.assign(size, 0);
		std::memcpy(m_Staging.data(), &header, sizeof(Header));
		if (!data.empty()) std::memcpy(m_Staging.data() + sizeof(Header), data.data(), data.size() * sizeof(uint32_t));
		m_Buffer->SetData(m_Staging.data(), size);
	}

}
