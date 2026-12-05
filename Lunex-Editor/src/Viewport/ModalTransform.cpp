#include "stpch.h"
#include "ModalTransform.h"

#include "Editor/Selection/EntitySelection.h"

#include <imgui.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdlib>

namespace Lunex {

	namespace {
		const ImU32 kAxisColors[3] = { IM_COL32(255, 54, 83, 255), IM_COL32(139, 220, 0, 255), IM_COL32(40, 144, 255, 255) };
		const char* kAxisNames[3] = { "X", "Y", "Z" };

		float SnapTo(float value, float step) { return step > 0.0f ? std::round(value / step) * step : value; }

		// Parameter along the line (point, dir) of its closest point to the ray
		std::optional<float> ClosestOnLine(const glm::vec3& point, const glm::vec3& dir, const ViewportProjection::Ray& ray) {
			const glm::vec3 w = point - ray.Origin;
			const float b = glm::dot(dir, ray.Direction), d = glm::dot(dir, w), e = glm::dot(ray.Direction, w);
			const float denom = 1.0f - b * b;
			if (denom < 1e-6f) return std::nullopt;
			return (b * e - d) / denom;
		}

		glm::mat3 Rotation(const glm::vec3& axis, float radians) { return glm::mat3(glm::rotate(glm::mat4(1.0f), radians, axis)); }
	}

	// ============================================================================
	// LIFETIME
	// ============================================================================

	void ModalTransform::Begin(Mode mode, EntitySelection& selection, const ViewportProjection& projection,
		PivotPoint pivot, TransformOrientation orientation) {
		if (mode == Mode::None || selection.IsEmpty()) return;
		m_Transform.Begin(selection, pivot, orientation);
		if (!m_Transform.IsActive()) return;
		m_Mode = mode;
		m_LocalAxes = SelectionTransform::ComputeAxes(selection, TransformOrientation::Local);
		m_StartMouse = ToVec2(ImGui::GetMousePos());
		m_PivotScreen = projection.WorldToScreen(m_Transform.GetPivot()).value_or(m_StartMouse);
		m_Constraint = Constraint::None;
		m_LocalConstraint = false;
		m_Angle = 0.0f;
		m_LastScreenAngle = std::atan2(-(m_StartMouse.y - m_PivotScreen.y), m_StartMouse.x - m_PivotScreen.x);
		m_Typed.clear();
	}

	void ModalTransform::Cancel() {
		if (!IsActive()) return;
		m_Transform.Cancel();
		m_Mode = Mode::None;
	}

	void ModalTransform::Confirm() {
		m_Transform.End();
		m_Mode = Mode::None;
	}

	// ============================================================================
	// INPUT
	// ============================================================================

	void ModalTransform::SetConstraint(int axis, bool plane) {
		const Constraint wanted = plane ? Constraint::Plane : Constraint::Axis;
		if (m_Constraint == wanted && m_Axis == axis) {
			// Same key again: global -> local -> free
			if (!m_LocalConstraint) m_LocalConstraint = true;
			else { m_Constraint = Constraint::None; m_LocalConstraint = false; }
			return;
		}
		m_Constraint = wanted;
		m_Axis = axis;
		m_LocalConstraint = false;
	}

	void ModalTransform::HandleKeys() {
		const ImGuiIO& io = ImGui::GetIO();
		const ImGuiKey axisKeys[3] = { ImGuiKey_X, ImGuiKey_Y, ImGuiKey_Z };
		for (int i = 0; i < 3; i++)
			if (ImGui::IsKeyPressed(axisKeys[i], false)) SetConstraint(i, io.KeyShift);

		// Typed amount: digits and a decimal point; '-' flips the sign
		for (int i = 0; i < io.InputQueueCharacters.Size; i++) {
			const ImWchar c = io.InputQueueCharacters[i];
			if ((c >= '0' && c <= '9') || (c == '.' && m_Typed.find('.') == std::string::npos)) m_Typed.push_back(static_cast<char>(c));
			else if (c == '-') {
				if (!m_Typed.empty() && m_Typed[0] == '-') m_Typed.erase(0, 1);
				else m_Typed.insert(m_Typed.begin(), '-');
			}
		}
		if (ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, false) && io.InputQueueCharacters.Size == 0) {
			if (!m_Typed.empty() && m_Typed[0] == '-') m_Typed.erase(0, 1);
			else m_Typed.insert(m_Typed.begin(), '-');
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !m_Typed.empty()) m_Typed.pop_back();
	}

	bool ModalTransform::HasTypedValue() const {
		return !m_Typed.empty() && m_Typed != "-" && m_Typed != "." && m_Typed != "-.";
	}

	float ModalTransform::TypedValue() const {
		return static_cast<float>(std::strtod(m_Typed.c_str(), nullptr));
	}

	glm::vec3 ModalTransform::AxisWorld(int axis) const {
		return m_LocalConstraint ? glm::normalize(m_LocalAxes[axis]) : glm::vec3(axis == 0, axis == 1, axis == 2);
	}

	// ============================================================================
	// TRANSFORM
	// ============================================================================

	TransformDelta ModalTransform::ComputeDelta(const ViewportProjection& projection, bool snapping, const SnapSettings& snap) {
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
		const glm::vec3 pivot = m_Transform.GetPivot();
		const glm::mat3 frame = m_Transform.GetAxes();
		const bool typed = HasTypedValue();
		glm::mat3 worldLinear(1.0f);
		TransformDelta delta;
		char amount[96] = {};

		switch (m_Mode) {
			case Mode::Move: {
				glm::vec3 move(0.0f);
				if (typed) move = (m_Constraint == Constraint::None ? glm::vec3(1, 0, 0) : AxisWorld(m_Axis)) * TypedValue();
				else if (m_Constraint == Constraint::Axis) {
					const glm::vec3 dir = AxisWorld(m_Axis);
					const auto s0 = ClosestOnLine(pivot, dir, projection.ScreenToRay(m_StartMouse));
					const auto s1 = ClosestOnLine(pivot, dir, projection.ScreenToRay(mouse));
					if (s0 && s1) move = dir * (snapping ? SnapTo(*s1 - *s0, snap.Translate) : *s1 - *s0);
				}
				else {
					const glm::vec3 normal = m_Constraint == Constraint::Plane ? AxisWorld(m_Axis) : projection.ViewForward();
					const auto a = projection.ScreenToPlane(m_StartMouse, pivot, normal);
					const auto b = projection.ScreenToPlane(mouse, pivot, normal);
					if (!a || !b) { const auto a2 = projection.ScreenToPlane(m_StartMouse, pivot, -normal), b2 = projection.ScreenToPlane(mouse, pivot, -normal); if (a2 && b2) move = *b2 - *a2; }
					else move = *b - *a;
					if (snapping) {
						// Snap along the axes of the orientation
						glm::vec3 local = glm::transpose(frame) * move;
						for (int i = 0; i < 3; i++) local[i] = SnapTo(local[i], snap.Translate);
						move = frame * local;
					}
				}
				delta.Translation = move;
				snprintf(amount, sizeof(amount), "D: %.4g  %.4g  %.4g  (%.4g)", move.x, move.y, move.z, glm::length(move));
				break;
			}
			case Mode::Rotate: {
				const float screenAngle = std::atan2(-(mouse.y - m_PivotScreen.y), mouse.x - m_PivotScreen.x);
				float step = screenAngle - m_LastScreenAngle;
				if (step > glm::pi<float>()) step -= glm::two_pi<float>();
				else if (step < -glm::pi<float>()) step += glm::two_pi<float>();
				m_Angle += step;
				m_LastScreenAngle = screenAngle;

				// Counter-clockwise on screen = around the axis that points at the viewer
				const glm::vec3 toViewer = -projection.ViewForward();
				glm::vec3 axis = toViewer;
				float angle = m_Angle;
				if (m_Constraint != Constraint::None) {
					axis = AxisWorld(m_Axis);
					if (glm::dot(axis, toViewer) < 0.0f) angle = -angle;
				}
				float degrees = typed ? TypedValue() : glm::degrees(angle);
				if (!typed && snapping) degrees = SnapTo(degrees, snap.Rotate);
				worldLinear = Rotation(axis, glm::radians(degrees));
				snprintf(amount, sizeof(amount), "%.2f deg", degrees);
				break;
			}
			case Mode::Scale: {
				const float startDistance = std::max(glm::length(m_StartMouse - m_PivotScreen), 4.0f);
				float factor = typed ? TypedValue() : glm::length(mouse - m_PivotScreen) / startDistance;
				if (!typed && snapping) factor = SnapTo(factor, snap.Scale);
				glm::vec3 scale(factor);
				glm::mat3 axes(1.0f);
				if (m_Constraint != Constraint::None) {
					// Scale in the axes of the constraint
					axes = m_LocalConstraint ? m_LocalAxes : glm::mat3(1.0f);
					scale = glm::vec3(m_Constraint == Constraint::Axis ? 1.0f : factor);
					scale[m_Axis] = m_Constraint == Constraint::Axis ? factor : 1.0f;
				}
				worldLinear = axes * glm::mat3(glm::scale(glm::mat4(1.0f), scale)) * glm::transpose(axes);
				snprintf(amount, sizeof(amount), "%.4g", factor);
				break;
			}
			default: break;
		}

		// SelectionTransform wants the rotation / scale in the axes of its orientation
		delta.Linear = glm::transpose(frame) * worldLinear * frame;

		static const char* names[] = { "", "Move", "Rotate", "Scale" };
		m_Header = names[static_cast<int>(m_Mode)];
		if (m_Constraint != Constraint::None)
			m_Header += std::string(m_Constraint == Constraint::Plane ? "  plane without " : "  along ") + kAxisNames[m_Axis] + (m_LocalConstraint ? " (local)" : "");
		m_Header += "   ";
		m_Header += typed ? "[" + m_Typed + "]" : amount;
		return delta;
	}

	void ModalTransform::Update(const ViewportProjection& projection, const SnapSettings& snap) {
		if (!IsActive()) return;
		HandleKeys();
		const bool snapping = snap.Enabled != ImGui::GetIO().KeyCtrl;
		m_Transform.Apply(ComputeDelta(projection, snapping, snap));
		DrawGuides(projection);
		DrawHeader(projection);

		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) Cancel();
		else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
			ImGui::IsMouseClicked(ImGuiMouseButton_Left)) Confirm();
	}

	// ============================================================================
	// DRAWING
	// ============================================================================

	void ModalTransform::DrawGuides(const ViewportProjection& projection) const {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const glm::vec3 pivot = m_Transform.GetPivot();
		if (m_Constraint != Constraint::None) {
			// Constrained axis (or the two axes of the plane) through the pivot
			for (int i = 0; i < 3; i++) {
				if ((m_Constraint == Constraint::Axis) != (i == m_Axis)) continue;
				const glm::vec3 dir = AxisWorld(i);
				const auto a = projection.WorldToScreen(pivot - dir * 1000.0f), b = projection.WorldToScreen(pivot + dir * 1000.0f);
				const auto c = projection.WorldToScreen(pivot), d = projection.WorldToScreen(pivot + dir);
				if (a && b) dl->AddLine(ToImVec2(*a), ToImVec2(*b), kAxisColors[i], 1.5f);
				else if (c && d) {   // the far ends are behind the camera: extend the visible part
					const glm::vec2 s = glm::normalize(*d - *c + glm::vec2(1e-6f)) * 4000.0f;
					dl->AddLine(ToImVec2(*c - s), ToImVec2(*c + s), kAxisColors[i], 1.5f);
				}
			}
		}
		if (m_Mode == Mode::Rotate || m_Mode == Mode::Scale) {
			// Dashed line from the pivot to the mouse
			const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
			const float length = glm::length(mouse - m_PivotScreen);
			const glm::vec2 dir = length > 0.0f ? (mouse - m_PivotScreen) / length : glm::vec2(0.0f);
			for (float t = 0.0f; t < length; t += 10.0f)
				dl->AddLine(ToImVec2(m_PivotScreen + dir * t), ToImVec2(m_PivotScreen + dir * std::min(t + 5.0f, length)), IM_COL32(230, 230, 230, 200), 1.0f);
		}
		dl->AddCircleFilled(ToImVec2(m_PivotScreen), 3.0f, IM_COL32(255, 255, 255, 220));
	}

	void ModalTransform::DrawHeader(const ViewportProjection& projection) const {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ViewportRect& rect = projection.GetRect();
		const std::string hint = "   X Y Z: axis (Shift: plane)   Ctrl: snap   Enter / click: confirm   Esc / right click: cancel";
		const ImVec2 size = ImGui::CalcTextSize((m_Header + hint).c_str());
		const ImVec2 p(rect.Min.x + 56.0f, rect.Min.y + 32.0f);
		dl->AddRectFilled(ImVec2(p.x - 8.0f, p.y - 4.0f), ImVec2(p.x + size.x + 8.0f, p.y + size.y + 4.0f), IM_COL32(20, 20, 20, 200), 4.0f);
		dl->AddText(p, IM_COL32(255, 255, 255, 255), m_Header.c_str());
		dl->AddText(ImVec2(p.x + ImGui::CalcTextSize(m_Header.c_str()).x, p.y), IM_COL32(160, 160, 160, 255), hint.c_str());
	}

}
