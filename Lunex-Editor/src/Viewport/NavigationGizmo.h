#pragma once

/**
 * @file NavigationGizmo.h
 * @brief Blender-style axes in the top right corner of the viewport
 *
 * Click an axis to look along it, drag to orbit, the button below toggles perspective /
 * orthographic. Also writes the name of the view in the top left corner.
 */

#include "ViewportProjection.h"

namespace Lunex {

	class EditorCamera;

	class NavigationGizmo {
	public:
		void Draw(EditorCamera& camera, const ViewportRect& viewport, bool viewportHovered);
		// Mouse over it (or dragging it): clicks there must not pick entities
		bool IsOver() const { return m_Over; }
		// Top of the view name (under the mode selector); 0: the top of the viewport
		void SetLabelTop(float y) { m_LabelTop = y; }

	private:
		bool m_Over = false;
		float m_LabelTop = 0.0f;
		bool m_Dragging = false;
	};

}
