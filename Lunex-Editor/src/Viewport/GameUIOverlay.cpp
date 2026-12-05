#include "stpch.h"
#include "GameUIOverlay.h"

#include "Editor/Selection/EntitySelection.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Systems/UISystem.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	void GameUIOverlay::Draw(Scene* scene, EntitySelection& selection, const ViewportRect& viewport, SceneMode mode, bool viewportHovered) {
		m_Editing = false;
		if (!scene || (mode == SceneMode::Edit && !ShowWhileEditing)) return;
		const bool play = mode == SceneMode::Play;
		Entity selected = selection.GetActive();
		const bool editing = !play && selected && selected.HasComponent<UIElementComponent>();
		const glm::vec2 size = viewport.Size();
		UISystem::Render(*scene, ImGui::GetWindowDrawList(), viewport.Min, size, play && viewportHovered,
			editing ? static_cast<uint32_t>(selected) : 0xFFFFFFFFu);
		if (!editing) { m_Drag = 0; return; }

		const float scale = std::max(std::min(size.x / UISystem::kReferenceWidth, size.y / UISystem::kReferenceHeight), 1e-4f);
		const ImVec2 mouse = ImGui::GetMousePos();
		auto& element = selected.GetComponent<UIElementComponent>();
		const glm::vec4 r = element.Rect;
		const ImVec2 corner(r.x + r.z, r.y + r.w);
		ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(corner.x - 5, corner.y - 5), ImVec2(corner.x + 5, corner.y + 5), IM_COL32(255, 150, 30, 255));
		const bool onCorner = std::abs(mouse.x - corner.x) < 9.0f && std::abs(mouse.y - corner.y) < 9.0f;
		const bool inside = mouse.x >= r.x && mouse.y >= r.y && mouse.x <= corner.x && mouse.y <= corner.y;
		if (viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			if (onCorner) m_Drag = 2;
			else {
				Entity picked = UISystem::Pick(*scene, { mouse.x, mouse.y });
				if (picked && picked != selected) { selection.Select(picked); m_Drag = 1; }
				else if (inside) m_Drag = 1;
			}
		}
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Drag = 0;
		m_Editing = m_Drag != 0 || onCorner || inside;
		if (m_Drag && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
			const ImVec2 d = ImGui::GetIO().MouseDelta;
			const glm::vec2 delta(d.x / scale, d.y / scale);
			const bool stretch = element.Anchor == UIElementComponent::AnchorPreset::Stretch;
			if (m_Drag == 1) { element.Position += delta; if (stretch) element.Size -= delta; }
			else if (stretch) element.Size -= delta;
			else {
				// The anchored side stays: anchors at the center / right move twice as much
				const int a = static_cast<int>(element.Anchor);
				const float ax = (a % 3) * 0.5f, ay = (a / 3) * 0.5f;
				element.Size = glm::max(element.Size + delta, glm::vec2(4.0f));
				element.Position += delta * glm::vec2(ax, ay);
			}
		}
	}

}
