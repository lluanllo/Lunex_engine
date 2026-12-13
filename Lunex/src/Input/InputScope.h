#pragma once

/**
 * @file InputScope.h
 * @brief Where a shortcut applies.
 *
 * Every action belongs to a scope: Global ones work anywhere, the others only while their place
 * is active (the viewport under the mouse, the focused node editor, timeline...). The place that
 * is active wins: when it binds a key, the Global actions on that same key stay quiet (Ctrl+C
 * copies nodes in the node editor and files in the Content Browser).
 *
 * Places report themselves while they draw (Activate). Key events arrive between two frames, so a
 * scope counts as active when it was reported this frame or the one before.
 */

#include <algorithm>
#include <string>
#include <vector>

namespace Lunex {

	namespace InputScope {
		inline const std::string Global = "Global";
		// Right mouse button held over the viewport: WASD / QE fly the editor camera
		inline const std::string FlyCamera = "Fly Camera";
	}

	class InputScopes {
	public:
		void Activate(const std::string& scope) {
			if (std::find(m_Current.begin(), m_Current.end(), scope) == m_Current.end()) m_Current.push_back(scope);
		}

		bool IsActive(const std::string& scope) const {
			return scope == InputScope::Global ||
				std::find(m_Current.begin(), m_Current.end(), scope) != m_Current.end() ||
				std::find(m_Previous.begin(), m_Previous.end(), scope) != m_Previous.end();
		}

		// Start of a frame: what was reported becomes the previous frame's
		void NextFrame() {
			m_Previous.swap(m_Current);
			m_Current.clear();
		}

		void Clear() { m_Current.clear(); m_Previous.clear(); }

	private:
		std::vector<std::string> m_Current, m_Previous;
	};

} // namespace Lunex
