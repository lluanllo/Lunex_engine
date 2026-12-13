#include "stpch.h"
#include "MotionHistory.h"

namespace Lunex::VulkanScene {

	glm::mat4 MotionHistory::BeginFrame(const glm::mat4& viewProj, bool track) {
		m_Track = track;
		const glm::mat4 previous = track && m_HasCamera ? m_ViewProj : viewProj;
		m_ViewProj = viewProj;
		m_HasCamera = track;
		if (!track) m_Previous.clear();
		return previous;
	}

	void MotionHistory::AssignPreviousModels(std::vector<DrawItem>& draws, std::vector<glm::mat4>& matrices) {
		if (!m_Track) return;
		m_Current.clear();
		std::unordered_map<int, uint32_t> occurrence;
		for (DrawItem& d : draws) {
			if (!d.TrackMotion || d.Entity < 0) continue;
			const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(d.Entity)) << 32) | occurrence[d.Entity]++;
			m_Current[key] = d.Model;
			const auto it = m_Previous.find(key);
			if (it == m_Previous.end() || it->second == d.Model) continue;   // new, or still
			d.PrevModel = static_cast<int>(matrices.size());
			matrices.push_back(it->second);
		}
		std::swap(m_Previous, m_Current);
	}

}
