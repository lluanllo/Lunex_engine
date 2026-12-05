#include "stpch.h"
#include "TransformGizmo.h"

#include "Editor/Selection/EntitySelection.h"
#include "Scene/Scene.h"

#include <imgui.h>
#include <ImGuizmo.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace Lunex {

	int TransformGizmo::ToImGuizmo(GizmoOperation operation) {
		switch (operation) {
			case GizmoOperation::Translate: return ImGuizmo::TRANSLATE;
			case GizmoOperation::Scale:     return ImGuizmo::SCALE;
			default:                        return ImGuizmo::ROTATE;
		}
	}

	bool TransformGizmo::IsOver() const {
		return m_Dragging || ImGuizmo::IsOver();
	}

	void TransformGizmo::Draw(EntitySelection& selection, const ViewportProjection& projection, GizmoOperation operation,
		PivotPoint pivot, TransformOrientation orientation, const SnapSettings& snap) {
		if (operation == GizmoOperation::None || selection.IsEmpty()) {
			if (m_Dragging) { m_Transform.End(); m_Dragging = false; }
			return;
		}

		const ViewportRect& rect = projection.GetRect();
		ImGuizmo::SetOrthographic(projection.IsOrthographic());
		ImGuizmo::SetDrawlist();
		ImGuizmo::SetRect(rect.Min.x, rect.Min.y, rect.Size().x, rect.Size().y);

		// Handles at the pivot (the active origin with individual origins), along the orientation axes
		if (!m_Dragging) {
			const PivotPoint at = pivot == PivotPoint::IndividualOrigins ? PivotPoint::ActiveElement : pivot;
			m_Start = glm::translate(glm::mat4(1.0f), SelectionTransform::ComputePivot(selection, at)) *
				glm::mat4(SelectionTransform::ComputeAxes(selection, orientation));
			m_Current = m_Start;
		}

		// Snapping: the toggle of the bar, Ctrl inverts it while dragging
		const bool snapping = snap.Enabled != ImGui::GetIO().KeyCtrl;
		const float step = operation == GizmoOperation::Rotate ? snap.Rotate : operation == GizmoOperation::Scale ? snap.Scale : snap.Translate;
		const float snapValues[3] = { step, step, step };

		glm::mat4 matrix = m_Current;
		ImGuizmo::Manipulate(glm::value_ptr(projection.GetView()), glm::value_ptr(projection.GetProjection()),
			static_cast<ImGuizmo::OPERATION>(ToImGuizmo(operation)), ImGuizmo::LOCAL, glm::value_ptr(matrix), nullptr, snapping ? snapValues : nullptr);

		if (ImGuizmo::IsUsing()) {
			if (!m_Dragging) {
				m_Transform.Begin(selection, pivot, orientation);
				m_Dragging = true;
			}
			m_Current = matrix;
			// Change since the drag began, in the axes of the orientation
			const glm::mat3 axes(m_Transform.GetAxes());
			const glm::mat3 startLinear(m_Start), currentLinear(m_Current);
			TransformDelta delta;
			delta.Translation = glm::vec3(m_Current[3]) - glm::vec3(m_Start[3]);
			delta.Linear = glm::transpose(axes) * (currentLinear * glm::inverse(startLinear)) * axes;
			m_Transform.Apply(delta);
		}
		else if (m_Dragging) {
			m_Transform.End();
			m_Dragging = false;
		}

		// Individual origins: mark the origin of every other selected entity
		if (pivot == PivotPoint::IndividualOrigins && selection.Count() > 1) {
			ImDrawList* dl = ImGui::GetWindowDrawList();
			for (Entity e : selection.GetAll()) {
				if (e == selection.GetActive() || !e.HasComponent<TransformComponent>()) continue;
				if (auto p = projection.WorldToScreen(glm::vec3(e.GetScene()->GetWorldTransform(e)[3]))) {
					dl->AddCircleFilled(ToImVec2(*p), 5.0f, IM_COL32(20, 20, 20, 200));
					dl->AddCircleFilled(ToImVec2(*p), 3.5f, IM_COL32(217, 130, 43, 255));
				}
			}
		}
	}

}
