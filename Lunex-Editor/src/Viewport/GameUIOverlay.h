#pragma once

/**
 * @file GameUIOverlay.h
 * @brief The in-game interface drawn over the viewport, and its editing while a UI element is
 *        selected (InterfaceGizmo)
 */

#include "InterfaceGizmo.h"
#include "ViewportProjection.h"
#include "Scene/Entity.h"
#include "Scene/Core/SceneMode.h"

namespace Lunex {

	class Scene;
	class EntitySelection;
	class SceneChange;

	class GameUIOverlay {
	public:
		// showInterface: while editing, every canvas; else the one of the selected element (they cover the scene)
		void Draw(Scene* scene, EntitySelection& selection, const ViewportProjection& projection, SceneMode mode, bool showInterface, bool hovered, bool focused);
		// The mouse is working on a UI element (clicks must not pick entities)
		bool IsEditing() const { return m_Editing; }
		// The loading screen of the game, over its interface
		void SetLoading(SceneChange& loading) { m_Loading = &loading; }

	private:
		InterfaceGizmo m_Gizmo;
		bool m_Editing = false;
		SceneChange* m_Loading = nullptr;
	};

}
