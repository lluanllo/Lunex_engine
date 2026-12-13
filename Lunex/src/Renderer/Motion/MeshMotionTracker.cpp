#include "stpch.h"
#include "MeshMotionTracker.h"

namespace Lunex {

	namespace {
		constexpr size_t kMaxViews = 16;          // more targets than this: the least recent are forgotten
		constexpr uint64_t kForgetAfter = 120;    // views not drawn for this many views
	}

	void MeshMotionTracker::BeginView() {
		m_Recording.clear();
	}

	void MeshMotionTracker::Record(int entity, const glm::mat4& model) {
		if (entity >= 0) m_Recording.emplace(entity, model);
	}

	ViewMotion MeshMotionTracker::EndView(uint64_t viewKey, const glm::mat4& viewProjection) {
		m_Frame++;
		ViewMotion motion;
		History& history = m_Views[viewKey];
		if (history.LastFrame != 0) {
			motion.HasHistory = true;
			motion.PreviousViewProjection = history.ViewProjection;
			for (const auto& [entity, model] : m_Recording) {
				const auto previous = history.Models.find(entity);
				if (previous == history.Models.end() || previous->second == model) continue;   // new, or still
				motion.Moved.push_back({ entity, previous->second * glm::inverse(model) });
			}
		}
		history.ViewProjection = viewProjection;
		history.Models.swap(m_Recording);
		history.LastFrame = m_Frame;
		m_Recording.clear();
		ForgetOldViews();
		return motion;
	}

	void MeshMotionTracker::ForgetOldViews() {
		if (m_Views.size() <= kMaxViews) return;
		for (auto it = m_Views.begin(); it != m_Views.end();) {
			if (m_Frame - it->second.LastFrame > kForgetAfter) it = m_Views.erase(it);
			else ++it;
		}
	}

}
