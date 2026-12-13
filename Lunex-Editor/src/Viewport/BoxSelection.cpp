#include "stpch.h"
#include "BoxSelection.h"

#include "Editor/Selection/EntitySelection.h"
#include "Scene/Scene.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr float kDragThreshold = 6.0f;   // pixels before a press becomes a box
	}

	void BoxSelection::Update(const ViewportRect& viewport, bool canStart) {
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
		if (!m_Pressed && canStart && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && viewport.Contains(mouse)) {
			m_Pressed = true;
			m_Start = mouse;
		}
		if (!m_Pressed) return;

		if (!m_Dragging && glm::length(mouse - m_Start) > kDragThreshold) m_Dragging = true;

		const glm::vec2 a = glm::clamp(glm::min(m_Start, mouse), viewport.Min, viewport.Max);
		const glm::vec2 b = glm::clamp(glm::max(m_Start, mouse), viewport.Min, viewport.Max);
		if (m_Dragging) {
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRectFilled(ToImVec2(a), ToImVec2(b), IM_COL32(255, 255, 255, 18));
			for (float x = a.x; x < b.x; x += 8.0f) {   // dashed outline
				dl->AddLine(ImVec2(x, a.y), ImVec2(std::min(x + 4.0f, b.x), a.y), IM_COL32(255, 255, 255, 220));
				dl->AddLine(ImVec2(x, b.y), ImVec2(std::min(x + 4.0f, b.x), b.y), IM_COL32(255, 255, 255, 220));
			}
			for (float y = a.y; y < b.y; y += 8.0f) {
				dl->AddLine(ImVec2(a.x, y), ImVec2(a.x, std::min(y + 4.0f, b.y)), IM_COL32(255, 255, 255, 220));
				dl->AddLine(ImVec2(b.x, y), ImVec2(b.x, std::min(y + 4.0f, b.y)), IM_COL32(255, 255, 255, 220));
			}
		}

		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			if (m_Dragging && b.x - a.x >= 1.0f && b.y - a.y >= 1.0f) {
				const ImGuiIO& io = ImGui::GetIO();
				m_Mode = io.KeyCtrl ? Mode::Subtract : io.KeyShift ? Mode::Add : Mode::Replace;
				// Image pixels, rows from the bottom (like the picking of the renderers)
				const float height = viewport.Size().y;
				m_Request = glm::ivec4(static_cast<int>(a.x - viewport.Min.x), static_cast<int>(height - (b.y - viewport.Min.y)),
					static_cast<int>(b.x - a.x), static_cast<int>(b.y - a.y));
				m_Waiting = true;
			}
			m_Pressed = false;
			m_Dragging = false;
		}
	}

	std::optional<glm::ivec4> BoxSelection::TakeRequest() {
		std::optional<glm::ivec4> request = m_Request;
		m_Request.reset();
		return request;
	}

	void BoxSelection::Resolve(EntitySelection& selection, Scene& scene, const std::vector<int>& entityIDs) {
		if (!m_Waiting) return;
		m_Waiting = false;
		if (m_Mode == Mode::Replace) selection.Clear();
		for (int id : entityIDs) {
			Entity e{ static_cast<entt::entity>(id), &scene };
			if (!scene.IsEntityValid(e)) continue;
			if (m_Mode == Mode::Subtract) selection.Remove(e);
			else if (!selection.Contains(e)) selection.Add(e);
		}
	}

}
