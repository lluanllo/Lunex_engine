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
		if (!m_Track) { m_PreviousBones.clear(); return; }
		m_Current.clear();
		m_CurrentBones.clear();
		std::unordered_map<int, uint32_t> occurrence;
		std::unordered_map<int, int> prevBones;   // entity -> last frame's palette in `matrices` (-1 = same)
		for (DrawItem& d : draws) {
			if (!d.TrackMotion || d.Entity < 0) continue;
			if (d.Skinned && d.BoneCount > 0) {
				auto [slot, first] = prevBones.try_emplace(d.Entity, -1);
				if (first) {
					const auto begin = matrices.begin() + d.BoneOffset;
					std::vector<glm::mat4>& now = m_CurrentBones[d.Entity];
					now.assign(begin, begin + d.BoneCount);
					const auto it = m_PreviousBones.find(d.Entity);
					if (it != m_PreviousBones.end() && it->second.size() == now.size() && it->second != now) {
						slot->second = static_cast<int>(matrices.size());
						matrices.insert(matrices.end(), it->second.begin(), it->second.end());
					}
				}
				d.PrevBones = slot->second;
			}
			const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(d.Entity)) << 32) | occurrence[d.Entity]++;
			m_Current[key] = d.Model;
			const auto it = m_Previous.find(key);
			if (it == m_Previous.end() || it->second == d.Model) continue;   // new, or still
			d.PrevModel = static_cast<int>(matrices.size());
			matrices.push_back(it->second);
		}
		std::swap(m_Previous, m_Current);
		std::swap(m_PreviousBones, m_CurrentBones);
	}

}
