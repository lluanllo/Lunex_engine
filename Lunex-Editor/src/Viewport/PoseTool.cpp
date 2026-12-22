#include "stpch.h"
#include "PoseTool.h"

#include "Editor/Pose/PoseSession.h"

#include <imgui.h>
#include <ImGuizmo.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace Lunex {

	namespace {
		// Blender's pose mode colours
		constexpr ImU32 kWire = IM_COL32(10, 10, 10, 230);
		constexpr ImU32 kFill = IM_COL32(150, 150, 150, 90);
		constexpr ImU32 kSelectedWire = IM_COL32(70, 130, 230, 255);
		constexpr ImU32 kSelectedFill = IM_COL32(70, 130, 230, 110);
		constexpr ImU32 kActiveWire = IM_COL32(150, 205, 255, 255);
		constexpr ImU32 kActiveFill = IM_COL32(120, 180, 255, 130);
		constexpr ImU32 kHoverWire = IM_COL32(230, 230, 230, 255);

		struct BoneShape {
			bool Visible = false;
			ImVec2 Head, Tail;
			std::array<ImVec2, 4> Ring;
		};

		// Octahedron from the head to the tail with its widest part at a tenth of the length
		BoneShape Shape(const PoseSession& session, const ViewportProjection& projection, int node) {
			BoneShape shape;
			const glm::mat4 world = session.NodeWorld(node);
			const float length = session.BoneLength(node);
			const glm::vec3 head = glm::vec3(world[3]);
			const glm::vec3 tail = glm::vec3(world * glm::vec4(0.0f, length, 0.0f, 1.0f));
			const float worldLength = glm::length(tail - head);
			if (worldLength <= 1e-6f) return shape;
			const glm::vec3 y = (tail - head) / worldLength;
			glm::vec3 x = glm::vec3(world[0]);
			x = glm::length(x - y * glm::dot(x, y)) > 1e-6f ? glm::normalize(x - y * glm::dot(x, y)) : glm::vec3(1.0f, 0.0f, 0.0f);
			const glm::vec3 z = glm::cross(x, y);
			const glm::vec3 ring = head + y * (worldLength * 0.1f);
			const float r = worldLength * 0.1f;
			const glm::vec3 points[4] = { ring + x * r, ring + z * r, ring - x * r, ring - z * r };

			auto h = projection.WorldToScreen(head), t = projection.WorldToScreen(tail);
			if (!h || !t) return shape;
			shape.Head = ToImVec2(*h);
			shape.Tail = ToImVec2(*t);
			for (int i = 0; i < 4; i++) {
				auto p = projection.WorldToScreen(points[i]);
				if (!p) return shape;
				shape.Ring[i] = ToImVec2(*p);
			}
			shape.Visible = true;
			return shape;
		}

		float SegmentDistance(const glm::vec2& p, const glm::vec2& a, const glm::vec2& b) {
			const glm::vec2 ab = b - a;
			const float len2 = glm::dot(ab, ab);
			const float t = len2 > 0.0f ? std::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
			return glm::length(p - (a + ab * t));
		}

		glm::mat4 Orthonormal(const glm::mat4& m) {
			glm::mat4 out(1.0f);
			for (int i = 0; i < 3; i++) {
				const glm::vec3 axis = glm::vec3(m[i]);
				out[i] = glm::vec4(glm::length(axis) > 1e-8f ? glm::normalize(axis) : glm::vec3(i == 0, i == 1, i == 2), 0.0f);
			}
			out[3] = m[3];
			return out;
		}
	}

	bool PoseTool::IsOver() const { return m_GizmoDragging || m_Modal != Modal::None || ImGuizmo::IsOver(); }

	void PoseTool::Cancel(PoseSession& session) {
		if (m_Modal != Modal::None) { session.RestoreManualPose(m_ModalUndo); session.EndTransform(false); }
		if (m_GizmoDragging) session.EndTransform(true);
		m_Modal = Modal::None;
		m_GizmoDragging = false;
		m_PressedOnImage = false;
	}

	void PoseTool::Draw(PoseSession& session, const ViewportProjection& projection, GizmoOperation operation, bool input) {
		m_Hovered = -1;
		if (!session.IsActive() || !session.HasPose()) return;

		const glm::vec2 mouse = ToVec2(ImGui::GetIO().MousePos);
		if (m_Modal != Modal::None) {
			UpdateModal(session, projection);
			DrawBones(session, projection);
			return;
		}

		DrawGizmo(session, projection, operation);
		const bool overGizmo = ImGuizmo::IsOver() || m_GizmoDragging;
		if (input && !overGizmo && projection.GetRect().Contains(mouse)) m_Hovered = PickBone(session, projection, mouse);
		DrawBones(session, projection);

		// A click (no drag) on the image selects the bone under the mouse; on nothing, none
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			m_PressedOnImage = input && !overGizmo;
		}
		if (m_PressedOnImage && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
			if (ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] <= 16.0f)
				session.Select(m_Hovered, ImGui::GetIO().KeyShift, false);
			m_PressedOnImage = false;
		}
		if (input && !ImGui::GetIO().WantTextInput) HandleKeys(session, projection);
	}

	void PoseTool::DrawBones(PoseSession& session, const ViewportProjection& projection) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ViewportRect& rect = projection.GetRect();
		dl->PushClipRect(ToImVec2(rect.Min), ToImVec2(rect.Max), true);
		// Unselected first, so the selection is drawn on top
		for (int pass = 0; pass < 2; pass++) {
			for (int node : session.GetBones()) {
				const bool selected = session.IsSelected(node);
				if ((pass == 1) != selected) continue;
				const BoneShape s = Shape(session, projection, node);
				if (!s.Visible) continue;
				const bool active = node == session.GetActiveBone();
				const ImU32 fill = active ? kActiveFill : selected ? kSelectedFill : kFill;
				ImU32 wire = active ? kActiveWire : selected ? kSelectedWire : kWire;
				if (node == m_Hovered && !selected) wire = kHoverWire;
				for (int i = 0; i < 4; i++) {
					const ImVec2& a = s.Ring[i];
					const ImVec2& b = s.Ring[(i + 1) % 4];
					dl->AddTriangleFilled(s.Head, a, b, fill);
					dl->AddTriangleFilled(s.Tail, a, b, fill);
				}
				const float thickness = selected || node == m_Hovered ? 1.8f : 1.2f;
				for (int i = 0; i < 4; i++) {
					dl->AddLine(s.Head, s.Ring[i], wire, thickness);
					dl->AddLine(s.Tail, s.Ring[i], wire, thickness);
					dl->AddLine(s.Ring[i], s.Ring[(i + 1) % 4], wire, thickness);
				}
			}
		}

		// Status of the last key action
		if (!session.GetMessage().empty()) {
			const ImVec2 at(rect.Min.x + 12.0f, rect.Max.y - 92.0f);
			dl->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 200), session.GetMessage().c_str());
			dl->AddText(at, IM_COL32(235, 235, 235, 255), session.GetMessage().c_str());
		}
		dl->PopClipRect();
	}

	int PoseTool::PickBone(PoseSession& session, const ViewportProjection& projection, const glm::vec2& mouse) const {
		int best = -1;
		float bestDistance = 1e30f;
		for (int node : session.GetBones()) {
			const BoneShape s = Shape(session, projection, node);
			if (!s.Visible) continue;
			const float width = std::max(10.0f, glm::length(ToVec2(s.Ring[0]) - ToVec2(s.Ring[2])) * 0.5f);
			const float d = SegmentDistance(mouse, ToVec2(s.Head), ToVec2(s.Tail));
			if (d <= width && d < bestDistance) { bestDistance = d; best = node; }
		}
		return best;
	}

	void PoseTool::DrawGizmo(PoseSession& session, const ViewportProjection& projection, GizmoOperation operation) {
		const int active = session.GetActiveBone();
		if (operation == GizmoOperation::None || active < 0 || !session.IsSelected(active)) {
			if (m_GizmoDragging) { session.EndTransform(); m_GizmoDragging = false; }
			return;
		}
		const ViewportRect& rect = projection.GetRect();
		ImGuizmo::SetOrthographic(projection.IsOrthographic());
		ImGuizmo::SetDrawlist();
		ImGuizmo::SetRect(rect.Min.x, rect.Min.y, rect.Size().x, rect.Size().y);
		ImGuizmo::PushID("PoseGizmo");

		if (!m_GizmoDragging) m_GizmoCurrent = m_GizmoStart = Orthonormal(session.NodeWorld(active));
		glm::mat4 matrix = m_GizmoCurrent;
		ImGuizmo::Manipulate(glm::value_ptr(projection.GetView()), glm::value_ptr(projection.GetProjection()),
			static_cast<ImGuizmo::OPERATION>(TransformGizmo::ToImGuizmo(operation)), ImGuizmo::LOCAL, glm::value_ptr(matrix));
		if (ImGuizmo::IsUsing()) {
			if (!m_GizmoDragging) { session.BeginTransform(); m_GizmoDragging = true; }
			m_GizmoCurrent = matrix;
			session.ApplyTransform(m_GizmoStart, m_GizmoCurrent);
		}
		else if (m_GizmoDragging) {
			session.EndTransform();
			m_GizmoDragging = false;
		}
		ImGuizmo::PopID();
	}

	void PoseTool::HandleKeys(PoseSession& session, const ViewportProjection& projection) {
		const ImGuiIO& io = ImGui::GetIO();
		auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
		const bool plain = !io.KeyCtrl && !io.KeyShift && !io.KeyAlt;

		if (pressed(ImGuiKey_A) && plain) session.SelectAll();
		if (pressed(ImGuiKey_A) && io.KeyAlt && !io.KeyCtrl) session.DeselectAll();
		if (pressed(ImGuiKey_RightBracket) && plain) session.SelectHierarchy(true);
		if (pressed(ImGuiKey_LeftBracket) && plain) session.SelectHierarchy(false);
		if (pressed(ImGuiKey_I) && plain) session.InsertKeys(KeyChannel::All);
		if (pressed(ImGuiKey_I) && io.KeyAlt && !io.KeyCtrl) session.DeleteKeys();

		if (io.KeyAlt && !io.KeyCtrl) {
			if (pressed(ImGuiKey_G)) session.ClearTransforms(KeyChannel::Location);
			if (pressed(ImGuiKey_R)) session.ClearTransforms(KeyChannel::Rotation);
			if (pressed(ImGuiKey_S)) session.ClearTransforms(KeyChannel::Scale);
			return;
		}
		if (!plain || session.GetSelected().empty()) return;
		if (pressed(ImGuiKey_G)) BeginModal(session, projection, Modal::Move);
		else if (pressed(ImGuiKey_R)) BeginModal(session, projection, Modal::Rotate);
		else if (pressed(ImGuiKey_S)) BeginModal(session, projection, Modal::Scale);
	}

	void PoseTool::BeginModal(PoseSession& session, const ViewportProjection& projection, Modal modal) {
		const int bone = session.GetActiveBone() >= 0 ? session.GetActiveBone() : *session.GetSelected().begin();
		m_ModalUndo = session.SaveManualPose();
		m_ModalStart = session.NodeWorld(bone);
		session.BeginTransform();
		if (!session.IsTransforming()) return;
		m_Modal = modal;
		m_Axis = -1;
		m_ModalMouse = ToVec2(ImGui::GetIO().MousePos);
		auto center = projection.WorldToScreen(glm::vec3(m_ModalStart[3]));
		m_ModalCenter = center ? *center : m_ModalMouse;
		m_PressedOnImage = false;
	}

	void PoseTool::UpdateModal(PoseSession& session, const ViewportProjection& projection) {
		const ImGuiIO& io = ImGui::GetIO();
		auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
		if (pressed(ImGuiKey_X)) m_Axis = m_Axis == 0 ? -1 : 0;
		if (pressed(ImGuiKey_Y)) m_Axis = m_Axis == 1 ? -1 : 1;
		if (pressed(ImGuiKey_Z)) m_Axis = m_Axis == 2 ? -1 : 2;

		const glm::vec2 mouse = ToVec2(io.MousePos);
		const glm::vec3 head = glm::vec3(m_ModalStart[3]);
		glm::mat4 current = m_ModalStart;
		glm::vec3 axis = m_Axis >= 0 ? glm::vec3(m_Axis == 0, m_Axis == 1, m_Axis == 2) : glm::vec3(0.0f);
		switch (m_Modal) {
			case Modal::Move: {
				const glm::vec3 normal = projection.ViewForward();
				auto a = projection.ScreenToPlane(m_ModalMouse, head, normal);
				auto b = projection.ScreenToPlane(mouse, head, normal);
				if (a && b) {
					glm::vec3 delta = *b - *a;
					if (m_Axis >= 0) delta = axis * glm::dot(delta, axis);
					current = glm::translate(glm::mat4(1.0f), delta) * m_ModalStart;
				}
				break;
			}
			case Modal::Rotate: {
				const glm::vec2 from = m_ModalMouse - m_ModalCenter, to = mouse - m_ModalCenter;
				float angle = std::atan2(to.y, to.x) - std::atan2(from.y, from.x);
				// On screen y goes down: following the mouse turns the bone about the view axis towards the camera
				glm::vec3 about = -projection.ViewForward();
				if (m_Axis >= 0) { if (glm::dot(axis, about) < 0.0f) angle = -angle; about = axis; }
				current = glm::translate(glm::mat4(1.0f), head) * glm::rotate(glm::mat4(1.0f), -angle, about) *
					glm::translate(glm::mat4(1.0f), -head) * m_ModalStart;
				break;
			}
			case Modal::Scale: {
				const float start = std::max(glm::length(m_ModalMouse - m_ModalCenter), 1.0f);
				const float factor = glm::length(mouse - m_ModalCenter) / start;
				const glm::vec3 scale = m_Axis >= 0 ? glm::vec3(1.0f) + axis * (factor - 1.0f) : glm::vec3(factor);
				current = glm::translate(glm::mat4(1.0f), head) * glm::scale(glm::mat4(1.0f), scale) *
					glm::translate(glm::mat4(1.0f), -head) * m_ModalStart;
				break;
			}
			case Modal::None: break;
		}
		session.ApplyTransform(m_ModalStart, current);

		// A line from the pivot to the mouse, as Blender draws it
		ImDrawList* dl = ImGui::GetWindowDrawList();
		if (m_Modal != Modal::Move) dl->AddLine(ToImVec2(m_ModalCenter), ToImVec2(mouse), IM_COL32(20, 20, 20, 200), 1.0f);
		const char* names[] = { "", "Move", "Rotate", "Scale" };
		const char* axes[] = { "X", "Y", "Z" };
		char label[64];
		snprintf(label, sizeof(label), "%s%s%s   (X/Y/Z axis, click or Enter: done, Esc: cancel)", names[int(m_Modal)],
			m_Axis >= 0 ? " along " : "", m_Axis >= 0 ? axes[m_Axis] : "");
		const ViewportRect& rect = projection.GetRect();
		dl->AddText(ImVec2(rect.Min.x + 13.0f, rect.Min.y + 79.0f), IM_COL32(0, 0, 0, 200), label);
		dl->AddText(ImVec2(rect.Min.x + 12.0f, rect.Min.y + 78.0f), IM_COL32(240, 240, 240, 255), label);

		const bool confirm = ImGui::IsMouseClicked(ImGuiMouseButton_Left) || pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter);
		const bool cancel = ImGui::IsMouseClicked(ImGuiMouseButton_Right) || pressed(ImGuiKey_Escape);
		if (cancel) {
			session.RestoreManualPose(m_ModalUndo);
			session.EndTransform(false);
			m_Modal = Modal::None;
		}
		else if (confirm) {
			session.EndTransform(true);
			m_Modal = Modal::None;
		}
	}

}
