#include "stpch.h"
#include "RenderSettingsTracker.h"

#include "Editor/Undo/UndoHistory.h"

#include <cstring>

namespace Lunex {

	// Compared and copied as bytes: the config is plain data
	bool RenderSettingsTracker::Check(UndoHistory& history) {
		const PostProcessConfig& config = PostProcessRenderer::GetConfig();
		if (!m_HasLast) {
			// Starting point: the project's settings are loaded by the first interaction
			std::memcpy(&m_Last, &config, sizeof(PostProcessConfig));
			m_HasLast = true;
			return true;
		}
		if (std::memcmp(&config, &m_Last, sizeof(PostProcessConfig)) == 0) return true;
		PostProcessConfig before, after;
		std::memcpy(&before, &m_Last, sizeof(PostProcessConfig));
		std::memcpy(&after, &config, sizeof(PostProcessConfig));
		std::memcpy(&m_Last, &config, sizeof(PostProcessConfig));
		std::weak_ptr<RenderSettingsTracker> self = weak_from_this();
		auto apply = [self](const PostProcessConfig& c) { if (const auto t = self.lock()) t->Restore(c); };
		history.Push({ "Render settings", [apply, before] { apply(before); }, [apply, after] { apply(after); } });
		return true;
	}

	void RenderSettingsTracker::Restore(const PostProcessConfig& config) {
		std::memcpy(&PostProcessRenderer::GetConfig(), &config, sizeof(PostProcessConfig));
		std::memcpy(&m_Last, &config, sizeof(PostProcessConfig));
		m_HasLast = true;
		if (OnRestored) OnRestored();
	}

}
