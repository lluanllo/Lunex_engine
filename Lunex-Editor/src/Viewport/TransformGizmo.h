#pragma once

/**
 * @file TransformGizmo.h
 * @brief Move / rotate / scale handles of the selection (ImGuizmo), in world space
 *
 * Works in perspective and orthographic views, with every pivot point and orientation, for
 * parented entities too: the handles change a TransformDelta that SelectionTransform applies.
 */

#include "SelectionTransform.h"
#include "ViewportProjection.h"
#include "ViewportSettings.h"

namespace Lunex {

	class EntitySelection;

	enum class GizmoOperation { None = -1, Translate, Rotate, Scale };

	class TransformGizmo {
	public:
		// Draws the handles in the current window (call inside the viewport window)
		void Draw(EntitySelection& selection, const ViewportProjection& projection, GizmoOperation operation,
			PivotPoint pivot, TransformOrientation orientation, const SnapSettings& snap);

		bool IsDragging() const { return m_Dragging; }
		// ImGuizmo::OPERATION of an operation (Rotate for None: e.g. posing bones)
		static int ToImGuizmo(GizmoOperation operation);
		// Mouse over a handle (a click there must not pick entities)
		bool IsOver() const;

	private:
		SelectionTransform m_Transform;
		glm::mat4 m_Start{ 1.0f }, m_Current{ 1.0f };
		bool m_Dragging = false;
	};

}
