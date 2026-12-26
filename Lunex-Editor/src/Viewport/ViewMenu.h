#pragma once

/**
 * @file ViewMenu.h
 * @brief The name of the view under the mode selector, and the menu it opens: look along an axis,
 * perspective or orthographic, and the saved views of the scene (go, save, rename, remove).
 */

#include "ViewportProjection.h"

#include <string>

namespace Lunex {

	class EditorCamera;
	class SceneViews;

	class ViewMenu {
	public:
		// `top`: the bottom of what is above it
		void Draw(EditorCamera& camera, SceneViews& views, const ViewportRect& viewport, float top);
		// Mouse over it or its menu (clicks there are not picks)
		bool IsOver() const { return m_Over; }

	private:
		void DrawSaved(EditorCamera& camera, SceneViews& views);

		bool m_Over = false;
		char m_Name[64] = {};
	};

}
