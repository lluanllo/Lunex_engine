#pragma once

/**
 * @file FramePacing.h
 * @brief How many frames a second the editor draws: while somebody works in it, and while another program
 * has the focus (it goes on, slowly: the card and the battery are for the other one).
 * Edited in Settings > Viewport > Editor Performance, saved per project (EditorSettings).
 */

#include "Core/FrameLimiter.h"

namespace Lunex {

	struct FramePacingPreferences {
		int FrameRateLimit = 120;       // 0: none
		bool SlowInBackground = true;
	};

	class FramePacing {
	public:
		FramePacingPreferences& GetPreferences() { return m_Preferences; }
		// Once a frame, before it is made. `fullSpeed`: a game that runs, a scene that loads, a test that measures
		void Wait(bool fullSpeed);

	private:
		static bool HasFocus();   // any of the editor's windows

		FramePacingPreferences m_Preferences;
		FrameLimiter m_Limiter;
	};

}
