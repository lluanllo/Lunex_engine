#pragma once

/**
 * @file OverlayPreferences.h
 * @brief How the editor draws its overlays: selection outline color, collider wireframes, gizmo
 * lines. Edited in Outline Preferences and Settings > Viewport, saved per project (EditorSettings).
 *
 * The outline's shape (thickness, hardness...) is OutlineRenderer::Config.
 */

#include <glm/glm.hpp>

namespace Lunex {

	struct OverlayPreferences {
		glm::vec4 OutlineColor = { 1.0f, 0.5f, 0.0f, 1.0f };
		glm::vec4 Collider2DColor = { 1.0f, 0.0f, 0.0f, 1.0f };
		glm::vec4 Collider3DColor = { 0.0f, 1.0f, 0.0f, 1.0f };
		float ColliderLineWidth = 4.0f;
		float GizmoLineWidth = 1.5f;   // frustums, lights
		bool ShowColliders2D = false;  // F3 toggles both
		bool ShowColliders3D = false;
		bool ShowNavigation = false;   // F4
	};

}
