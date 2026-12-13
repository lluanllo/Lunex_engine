#pragma once

/**
 * @file GameUIOverlay.h
 * @brief The in-game interface drawn over the viewport, and its editing while a UI element is
 *        selected (click selects elements, drag moves them, the corner resizes them)
 */

#include "ViewportProjection.h"
#include "Scene/Entity.h"
#include "Scene/Core/SceneMode.h"

namespace Lunex {

	class Scene;
	class EntitySelection;

	class GameUIOverlay {
	public:
		bool ShowWhileEditing = true;

		void Draw(Scene* scene, EntitySelection& selection, const ViewportRect& viewport, SceneMode mode, bool viewportHovered);
		// The mouse is working on a UI element (clicks must not pick entities)
		bool IsEditing() const { return m_Editing; }

	private:
		bool m_Editing = false;
		int m_Drag = 0;   // 1 move, 2 resize
	};

}
