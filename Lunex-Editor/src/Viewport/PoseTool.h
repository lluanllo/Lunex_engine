#pragma once

/**
 * @file PoseTool.h
 * @brief The viewport in Pose mode, like Blender's: the bones drawn as octahedra over the model
 * (grey, selected blue, active light blue), click to select (Shift adds), the gizmo or G / R / S
 * to pose the selected bones, and the pose keys:
 *   I keys the selection (Alt+I removes its keys at the frame), Alt+G / Alt+R / Alt+S clear
 *   location / rotation / scale, A selects all, Alt+A none, [ / ] the parent / child bone.
 * G / R / S follow the mouse; X / Y / Z hold a world axis, a click or Enter confirms, a right
 * click or Escape cancels.
 */

#include "ViewportProjection.h"
#include "TransformGizmo.h"

#include <glm/glm.hpp>

#include <string>

namespace Lunex {

	class PoseSession;

	class PoseTool {
	public:
		// `input`: the mouse and keys are the viewport's (hovered, no tool or overlay has them)
		void Draw(PoseSession& session, const ViewportProjection& projection, GizmoOperation operation, bool input);
		void Cancel(PoseSession& session);

		bool IsOver() const;                 // the gizmo is under the mouse or in use
		bool IsBusy() const { return m_Modal != Modal::None || m_GizmoDragging; }
		int GetHoveredBone() const { return m_Hovered; }

	private:
		enum class Modal { None, Move, Rotate, Scale };

		void DrawBones(PoseSession& session, const ViewportProjection& projection);
		int PickBone(PoseSession& session, const ViewportProjection& projection, const glm::vec2& mouse) const;
		void DrawGizmo(PoseSession& session, const ViewportProjection& projection, GizmoOperation operation);
		void HandleKeys(PoseSession& session, const ViewportProjection& projection);
		void BeginModal(PoseSession& session, const ViewportProjection& projection, Modal modal);
		void UpdateModal(PoseSession& session, const ViewportProjection& projection);

		int m_Hovered = -1;
		bool m_GizmoDragging = false;
		glm::mat4 m_GizmoStart{ 1.0f }, m_GizmoCurrent{ 1.0f };

		Modal m_Modal = Modal::None;
		int m_Axis = -1;                     // world axis held by X / Y / Z (-1: free)
		glm::mat4 m_ModalStart{ 1.0f };      // the active bone's world matrix at the start
		glm::vec2 m_ModalMouse{ 0.0f }, m_ModalCenter{ 0.0f };
		std::string m_ModalUndo;             // manual pose before it started (Escape puts it back)
		bool m_PressedOnImage = false;
	};

}
