#pragma once

/**
 * @file UndoShortcuts.h
 * @brief Drives the UndoHistory from the editor each frame: tells it when the user is idle
 * (no button held, no widget or tool active) so it can snapshot the edited scene, handles
 * Ctrl+Z / Ctrl+Shift+Z / Ctrl+Y and draws the history window.
 */

namespace Lunex {

	class SceneSession;

	namespace UndoShortcuts {

		// toolActive: a viewport tool owns the mouse (gizmo drag, G / R / S)
		void Update(const SceneSession& scenes, bool toolActive, bool* showHistory);

	}

}
