#pragma once

/**
 * @file EditorDockspace.h
 * @brief The window that fills the editor: menu bar on top and the dock space every panel
 * docks into. Panels are drawn between Begin and End. The first frame applies the user's
 * saved theme.
 */

#include "EditorLayouts.h"

namespace Lunex {

	class EditorDockspace {
	public:
		void Update() { EditorLayouts::LoadPending(); }   // out of the frame of Dear ImGui
		void Begin();
		void End();

	private:
		bool m_ThemeLoaded = false;
	};

}
