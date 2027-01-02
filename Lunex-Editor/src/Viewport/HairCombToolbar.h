#pragma once

/**
 * @file HairCombToolbar.h
 * @brief Hair Comb mode: one button per tool on the left side of the viewport (Comb, Lengthen,
 * Shorten, Smooth, Puff, Flatten), and the settings of the brush below the mode selector.
 */

#include <glm/glm.hpp>

namespace Lunex {

	class HairCombSession;

	class HairCombToolbar {
	public:
		void OnImGuiRender(HairCombSession& session, const glm::vec2& viewportMin, const glm::vec2& viewportSize, float top, bool enabled);
		// The row of settings. It goes to the next line past `wrapX`. True: Done was clicked
		static bool DrawSettings(HairCombSession& session, float wrapX);
		static const char* ToolName(HairCombSession& session);
	};

}
