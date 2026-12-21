#pragma once

/**
 * @file SceneOverlayRenderer.h
 * @brief What the editor draws over the rendered scene in the viewport framebuffer:
 * selection outlines (OutlineRenderer), collider wireframes and skeletons (DebugGizmos).
 */

#include "Scene/Core/SceneMode.h"

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class Framebuffer;
	class EditorCamera;
	class EntitySelection;

	struct OverlaySettings {
		bool Colliders2D = false;
		bool Colliders3D = false;
		bool Navigation = false;
		glm::vec4 Collider2DColor{ 1.0f };
		glm::vec4 Collider3DColor{ 1.0f };
		glm::vec4 OutlineColor{ 1.0f, 0.5f, 0.0f, 1.0f };   // single selection
		float ColliderLineWidth = 2.0f;
		float GizmoLineWidth = 2.0f;                        // light / camera billboards
		bool Visible = true;                                // the viewport's Overlays toggle
	};

	class SceneOverlayRenderer {
	public:
		// target: the viewport framebuffer, bound again after the outline passes
		void Render(Scene& scene, SceneMode state, const EditorCamera& camera, const EntitySelection& selection,
			Framebuffer& target, const OverlaySettings& settings);

	private:
		void BeginCamera(Scene& scene, SceneMode state, const EditorCamera& camera);
		void DrawSelectionOutlines(Scene& scene, const EditorCamera& camera, const EntitySelection& selection,
			Framebuffer& target, const glm::vec4& singleColor);
	};

}
