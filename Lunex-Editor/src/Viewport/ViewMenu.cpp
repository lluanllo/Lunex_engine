#include "stpch.h"
#include "ViewMenu.h"

#include "Editor/Viewport/SceneViews.h"
#include "Scene/Camera/EditorCamera.h"
#include "UI/Controls/ContextMenu.h"

#include <imgui.h>

#include <cstring>

namespace Lunex {

	namespace Menu = UI::ContextMenu;
	using UI::Icon;

	void ViewMenu::Draw(EditorCamera& camera, SceneViews& views, const ViewportRect& viewport, float top) {
		m_Over = false;
		if (viewport.Size().x < 300.0f || viewport.Size().y < 120.0f) return;

		const char* name = camera.GetViewName();
		const ImVec2 text = ImGui::CalcTextSize(name);
		const ImVec2 size(text.x + 26.0f, text.y + 6.0f);
		const ImVec2 pos(viewport.Min.x + 65.0f, (top > viewport.Min.y ? top : viewport.Min.y + 4.0f) + 3.0f);
		ImGui::SetCursorScreenPos(pos);
		if (ImGui::InvisibleButton("##ViewMenu", size)) {
			m_Name[0] = '\0';
			ImGui::OpenPopup("ViewMenuPopup");
		}
		const bool hovered = ImGui::IsItemHovered();
		const bool open = ImGui::IsPopupOpen("ViewMenuPopup");
		if (hovered && !open) ImGui::SetTooltip("Where the scene is seen from, and the saved views");
		m_Over = hovered || open;

		ImDrawList* dl = ImGui::GetWindowDrawList();
		if (hovered || open) dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(28, 28, 30, 215), 5.0f);
		const ImVec2 at(pos.x + 6.0f, pos.y + 3.0f);
		dl->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 160), name);
		dl->AddText(at, IM_COL32(230, 230, 230, hovered || open ? 255 : 200), name);
		const ImVec2 arrow(at.x + text.x + 9.0f, pos.y + size.y * 0.5f);
		dl->AddTriangleFilled(ImVec2(arrow.x - 4.0f, arrow.y - 2.0f), ImVec2(arrow.x + 4.0f, arrow.y - 2.0f), ImVec2(arrow.x, arrow.y + 3.0f),
			IM_COL32(200, 200, 200, hovered || open ? 255 : 150));

		ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y + size.y + 4.0f), ImGuiCond_Appearing);
		if (!Menu::Begin("ViewMenuPopup")) return;
		DrawSaved(camera, views);
		ImGui::Separator();
		if (Menu::BeginSubmenu("Look From", Icon::EntityCamera)) {
			using Axis = EditorCamera::ViewAxis;
			const struct { const char* Label; const char* Keys; Axis View; } axes[] = {
				{ "Front", "Num 1", Axis::Front }, { "Back", "Ctrl+Num 1", Axis::Back }, { "Right", "Num 3", Axis::Right },
				{ "Left", "Ctrl+Num 3", Axis::Left }, { "Top", "Num 7", Axis::Top }, { "Bottom", "Ctrl+Num 7", Axis::Bottom },
			};
			for (const auto& axis : axes)
				if (Menu::Item(axis.Label, Icon::EntityCamera, axis.Keys)) camera.SnapToAxis(axis.View);
			Menu::EndSubmenu();
		}
		if (Menu::CheckItem("Orthographic", Icon::BoxSelect, camera.IsOrthographic(), "Num 5")) camera.ToggleOrthographic();
		Menu::End();
	}

	void ViewMenu::DrawSaved(EditorCamera& camera, SceneViews& views) {
		Menu::Section("Saved Views");
		if (!views.CanSave()) {
			Menu::Item("Save the scene first", Icon::Info, nullptr, false);
			return;
		}
		const std::vector<EditorView> saved = views.Saved();   // (a copy: an item may change them)
		for (size_t i = 0; i < saved.size(); i++) {
			ImGui::PushID(static_cast<int>(i));
			const std::string keys = "Shift+" + std::to_string(i + 1);
			if (Menu::Item(saved[i].Name.c_str(), Icon::EntityCamera, i < 9 ? keys.c_str() : nullptr)) views.Go(i, camera);
			ImGui::PopID();
		}
		if (!saved.empty() && Menu::BeginSubmenu("Change", Icon::Pencil)) {
			for (size_t i = 0; i < saved.size(); i++) {
				ImGui::PushID(static_cast<int>(i));
				if (Menu::BeginSubmenu(saved[i].Name.c_str(), Icon::EntityCamera)) {
					const std::string keys = "Ctrl+" + std::to_string(i + 1);
					if (Menu::Item("Replace With This View", Icon::Refresh, i < 9 ? keys.c_str() : nullptr)) views.Save(i, camera);
					if (Menu::DangerItem("Remove", Icon::Trash)) views.Remove(i);
					Menu::EndSubmenu();
				}
				ImGui::PopID();
			}
			Menu::EndSubmenu();
		}
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(230.0f);
		const bool enter = ImGui::InputTextWithHint("##ViewName", "Name a place and press Enter", m_Name, sizeof(m_Name), ImGuiInputTextFlags_EnterReturnsTrue);
		if (enter || Menu::Item("Save This View", Icon::Plus)) {
			views.Save(saved.size(), camera, m_Name);
			m_Name[0] = '\0';
			if (enter) ImGui::CloseCurrentPopup();
		}
	}

}
