#include "stpch.h"
#include "UIEditorPanel.h"
#include "Editor/Layout/EditorLayouts.h"

#include "Editor/Entities/EntityOperations.h"
#include "Editor/Selection/EntitySelection.h"
#include "Interface/UILayout.h"
#include "Interface/UIText.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Systems/UISystem.h"
#include "UI/Icons/Icons.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/UICore.h"
#include "UI/UILayout.h"

#include "UI/Controls/ContextMenu.h"
#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		struct Device { const char* Name; glm::vec2 Size; };
		const Device kDevices[] = {
			{ "1920 x 1080 (Full HD)", { 1920, 1080 } }, { "1280 x 720 (HD)", { 1280, 720 } }, { "2560 x 1440 (QHD)", { 2560, 1440 } }, { "3840 x 2160 (4K)", { 3840, 2160 } },
			{ "3440 x 1440 (21:9)", { 3440, 1440 } }, { "5120 x 1440 (32:9)", { 5120, 1440 } }, { "1280 x 800 (Steam Deck)", { 1280, 800 } }, { "1024 x 768 (4:3)", { 1024, 768 } },
			{ "2340 x 1080 (phone)", { 2340, 1080 } }, { "2048 x 1536 (tablet)", { 2048, 1536 } }, { "Custom", { 0, 0 } },
		};
		constexpr int kDeviceCount = static_cast<int>(std::size(kDevices));

		bool IsElement(Entity e) { return e && e.HasComponent<UIElementComponent>(); }
	}

	void UIEditorPanel::SetContext(const Ref<Scene>& scene, bool editing) {
		if (scene != m_Scene || editing != m_Editing) { StopPreview(); m_Only = 0xFFFFFFFFu; }
		m_Scene = scene;
		m_Editing = editing;
	}

	glm::vec2 UIEditorPanel::DeviceSize() const {
		glm::vec2 size = kDevices[m_Device].Size.x > 0.0f ? kDevices[m_Device].Size : m_Custom;
		return m_Portrait ? glm::vec2(size.y, size.x) : size;
	}

	void UIEditorPanel::StartPreview() {
		if (!m_Scene || !m_Editing) return;
		UISystem::Reset();
		m_Preview = UISystem::CopyInterface(*m_Scene);
		m_Log.clear();
	}

	void UIEditorPanel::StopPreview() {
		if (!m_Preview) return;
		m_Preview = nullptr;
		UISystem::Reset();
	}

	// ============================================================================
	// WINDOW
	// ============================================================================

	void UIEditorPanel::OnImGuiRender() {
		if (!m_Open) { StopPreview(); return; }
		// Next to the hierarchy and the properties, which are used with it
		const ImGuiViewport* screen = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(ImVec2(screen->WorkPos.x + screen->WorkSize.x * 0.235f, screen->WorkPos.y + 60.0f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSize(ImVec2(screen->WorkSize.x * 0.755f, screen->WorkSize.y * 0.78f), ImGuiCond_FirstUseEver);
		EditorLayouts::Place("UI Editor");
		if (ImGui::Begin("UI Editor", &m_Open) && m_Scene) {
			if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) Shortcuts::Activate(ShortcutScope::InterfaceEditor);
			DrawToolbar();
			const float side = 280.0f, below = 190.0f;
			ImGui::BeginChild("##side", ImVec2(side, 0.0f), ImGuiChildFlags_None);
			if (ImGui::CollapsingHeader("Add", ImGuiTreeNodeFlags_DefaultOpen)) DrawPalette();
			if (ImGui::CollapsingHeader("Elements", ImGuiTreeNodeFlags_DefaultOpen)) DrawTree();
			ImGui::EndChild();
			ImGui::SameLine();
			ImGui::BeginGroup();
			static bool s_Data = false;
			ImGui::BeginChild("##canvas", ImVec2(0.0f, s_Data ? -below - ImGui::GetFrameHeightWithSpacing() : -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_None,
				ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
			DrawCanvas();
			ImGui::EndChild();
			s_Data = ImGui::CollapsingHeader("Variables and translations");
			if (s_Data && UI::BeginTabBar("##data")) {
				if (ImGui::BeginTabItem("Variables")) { DrawVariables(); ImGui::EndTabItem(); }
				if (ImGui::BeginTabItem("Translations")) { DrawTranslations(); ImGui::EndTabItem(); }
				ImGui::EndTabBar();
			}
			ImGui::EndGroup();
		}
		ImGui::End();
	}

	void UIEditorPanel::DrawToolbar() {
		using UI::Icon;
		using UI::IconButton;
		ImGui::SetNextItemWidth(190.0f);
		if (ImGui::BeginCombo("##device", kDevices[m_Device].Name)) {
			for (int i = 0; i < kDeviceCount; i++) if (ImGui::Selectable(kDevices[i].Name, i == m_Device)) m_Device = i;
			ImGui::EndCombo();
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Screen the interface is shown on");
		if (kDevices[m_Device].Size.x <= 0.0f) {
			ImGui::SameLine();
			ImGui::SetNextItemWidth(120.0f);
			if (ImGui::DragFloat2("##custom", &m_Custom.x, 1.0f, 64.0f, 8192.0f, "%.0f")) m_Custom = glm::clamp(m_Custom, glm::vec2(64.0f), glm::vec2(8192.0f));
		}
		ImGui::SameLine();
		if (IconButton("##rotate", Icon::Rotate, { .Selected = m_Portrait, .Tooltip = "Portrait / landscape" })) m_Portrait = !m_Portrait;
		ImGui::SameLine();
		if (IconButton("##fit", Icon::Frame, { .Selected = m_Zoom == 0.0f, .Tooltip = "Fit the canvas (F). Wheel: zoom. Middle button: move" })) { m_Zoom = 0.0f; m_Pan = glm::vec2(0.0f); }
		ImGui::SameLine(0.0f, 14.0f);
		if (IconButton("##snap", Icon::Magnet, { .Selected = m_Snap, .Tooltip = "Stick to the edges and centers of the others (Alt: not now)" })) m_Snap = !m_Snap;
		ImGui::SameLine();
		if (IconButton("##grid", Icon::Grid, { .Selected = m_Grid, .Tooltip = "Grid (right click: its size)" })) m_Grid = !m_Grid;
		if (ImGui::BeginPopupContextItem("##gridsize")) {
			ImGui::SetNextItemWidth(100.0f);
			ImGui::DragFloat("Units", &m_GridSize, 0.5f, 1.0f, 200.0f, "%.0f");
			ImGui::EndPopup();
		}
		ImGui::SameLine();
		if (IconButton("##anchors", Icon::Link, { .Selected = m_Anchors, .Tooltip = "Show the anchors: the points of the parent the element keeps its distance to" })) m_Anchors = !m_Anchors;
		ImGui::SameLine(0.0f, 14.0f);
		DrawAlign();
		ImGui::SameLine(0.0f, 14.0f);
		ImGui::SetNextItemWidth(90.0f);
		ImGui::Combo("##background", &m_Background, "Dark\0Light\0Game\0");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Background");
		if (!Localization::Languages().empty()) {
			ImGui::SameLine();
			ImGui::SetNextItemWidth(70.0f);
			if (ImGui::BeginCombo("##language", Localization::Language().c_str())) {
				const auto languages = Localization::Languages();
				for (const auto& code : languages) if (ImGui::Selectable(code.c_str(), code == Localization::Language())) Localization::SetLanguage(code);
				ImGui::EndCombo();
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Language of the texts (#key)");
		}
		ImGui::SameLine(0.0f, 14.0f);
		if (!m_Preview) {
			ImGui::BeginDisabled(!m_Editing);
			if (ImGui::Button("Try it")) StartPreview();
			ImGui::EndDisabled();
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Use the interface here: buttons, animations, keyboard and gamepad");
		}
		else {
			ImGui::PushStyleColor(ImGuiCol_Button, UI::Colors::Primary().ToImVec4());
			const bool stop = ImGui::Button("Stop");
			ImGui::PopStyleColor();
			if (stop) StopPreview();
		}
	}

	void UIEditorPanel::DrawAlign() {
		using A = InterfaceGizmo::Align;
		struct Button { A How; const char* Tip; };
		static const Button buttons[] = {
			{ A::Left, "Align left" }, { A::CenterX, "Center horizontally" }, { A::Right, "Align right" },
			{ A::Top, "Align top" }, { A::CenterY, "Center vertically" }, { A::Bottom, "Align bottom" },
			{ A::SpaceX, "Same horizontal gap between three or more" }, { A::SpaceY, "Same vertical gap between three or more" } };
		ImGui::BeginDisabled(!m_Editing || m_Preview || !IsElement(m_Selection.GetActive()));
		for (int i = 0; i < 8; i++) {
			if (i) ImGui::SameLine(0.0f, 2.0f);
			ImGui::PushID(i);
			const float s = ImGui::GetFrameHeight();
			const ImVec2 p = ImGui::GetCursorScreenPos();
			if (ImGui::Button("##align", ImVec2(s, s))) InterfaceGizmo::AlignSelection(*m_Scene, m_Selection, buttons[i].How);
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s (one: in its parent, several: to the active one)", buttons[i].Tip);
			// A line and two boxes against it
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
			const bool vertical = i == 3 || i == 4 || i == 5 || i == 7;
			auto box = [&](float x, float y, float w, float h) {
				const ImVec2 a = vertical ? ImVec2(p.x + y * s, p.y + x * s) : ImVec2(p.x + x * s, p.y + y * s), e = vertical ? ImVec2(h * s, w * s) : ImVec2(w * s, h * s);
				dl->AddRectFilled(a, ImVec2(a.x + e.x, a.y + e.y), color, 1.0f);
			};
			if (i >= 6) { box(0.2f, 0.25f, 0.12f, 0.5f); box(0.44f, 0.25f, 0.12f, 0.5f); box(0.68f, 0.25f, 0.12f, 0.5f); }
			else {
				const int k = i % 3;
				box(k == 0 ? 0.2f : k == 1 ? 0.47f : 0.74f, 0.18f, 0.06f, 0.64f);
				box(k == 0 ? 0.3f : k == 1 ? 0.22f : 0.2f, 0.27f, k == 1 ? 0.56f : 0.5f, 0.18f);
				box(k == 0 ? 0.3f : k == 1 ? 0.32f : 0.4f, 0.55f, k == 1 ? 0.36f : 0.3f, 0.18f);
			}
			ImGui::PopID();
		}
		ImGui::EndDisabled();
	}

	// ============================================================================
	// CANVAS
	// ============================================================================

	void UIEditorPanel::DrawCanvas() {
		const ImVec2 origin = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
		if (avail.x < 32.0f || avail.y < 32.0f) return;
		ImGui::InvisibleButton("##area", avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
		ImGuiIO& io = ImGui::GetIO();
		ImDrawList* dl = ImGui::GetWindowDrawList();

		// ---- View
		const glm::vec2 device = DeviceSize();
		const float fit = std::min((avail.x - 48.0f) / device.x, (avail.y - 48.0f) / device.y);
		float zoom = m_Zoom > 0.0f ? m_Zoom : fit;
		const glm::vec2 middle(origin.x + avail.x * 0.5f, origin.y + avail.y * 0.5f);
		if (hovered && io.MouseWheel != 0.0f && !m_Preview) {
			const float next = std::clamp(zoom * std::pow(1.15f, io.MouseWheel), 0.05f, 8.0f);
			const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
			m_Pan = mouse - middle - (mouse - middle - m_Pan) * (next / zoom);   // what is under the mouse stays
			m_Zoom = zoom = next;
		}
		if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
			if (m_Zoom <= 0.0f) m_Zoom = zoom;
			m_Pan += glm::vec2(io.MouseDelta.x, io.MouseDelta.y);
		}
		const glm::vec2 size = device * zoom, min = glm::round(middle + m_Pan - size * 0.5f), max = min + size;

		// ---- Background
		const ImVec2 a(min.x, min.y), b(max.x, max.y);
		dl->PushClipRect(origin, ImVec2(origin.x + avail.x, origin.y + avail.y), true);
		dl->AddRectFilled(origin, ImVec2(origin.x + avail.x, origin.y + avail.y), IM_COL32(16, 17, 20, 255));
		dl->AddRectFilled(a, b, m_Background == 1 ? IM_COL32(205, 208, 214, 255) : IM_COL32(38, 41, 48, 255));
		if (m_Background == 2 && GameImage) if (const uint64_t image = GameImage()) dl->AddImage((ImTextureID)(intptr_t)image, a, b, ImVec2(0, 1), ImVec2(1, 0));
		const float unit = UILayout::CanvasScale(UILayout::ScaleMode::Fit, { UISystem::kReferenceWidth, UISystem::kReferenceHeight }, device, 0.0f) * zoom;
		if (m_Grid && !m_Preview) {
			float step = m_GridSize * unit;
			while (step < 8.0f) step *= 2.0f;
			const ImU32 line = m_Background == 1 ? IM_COL32(0, 0, 0, 22) : IM_COL32(255, 255, 255, 14);
			for (float x = min.x; x < max.x; x += step) dl->AddLine(ImVec2(x, min.y), ImVec2(x, max.y), line);
			for (float y = min.y; y < max.y; y += step) dl->AddLine(ImVec2(min.x, y), ImVec2(max.x, y), line);
		}
		dl->AddRect(ImVec2(a.x - 1.0f, a.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f), IM_COL32(90, 95, 108, 255));

		// ---- Interface
		UISystem::View view;
		view.Min = min;
		view.Size = size;
		view.Zoom = zoom;
		view.Design = true;
		view.Only = m_Only;
		if (m_Preview) {
			view.Running = view.Pointer = view.Keys = true;
			view.Pointer = hovered;
			view.Keys = ImGui::IsWindowFocused() && (!io.WantTextInput || UISystem::IsTyping());
			UISystem::Render(*m_Preview, dl, view);
			for (const UISystem::Action& action : UISystem::ConsumeActions()) {
				static const char* names[] = { "None", "Load Scene", "Pause", "Resume", "Quit Game", "Save Game", "Load Game" };
				const int type = std::clamp(static_cast<int>(action.Type), 0, 6);
				m_Log.push_back(std::string(names[type]) + (action.Target.empty() ? "" : ": " + action.Target));
				if (m_Log.size() > 5) m_Log.erase(m_Log.begin());
			}
			float y = origin.y + 8.0f;
			for (const std::string& line : m_Log) { dl->AddText(ImVec2(origin.x + 10.0f, y), IM_COL32(150, 200, 255, 255), line.c_str()); y += ImGui::GetTextLineHeightWithSpacing(); }
			dl->PopClipRect();
			return;
		}
		Entity active = m_Selection.GetActive();
		if (IsElement(active)) view.Highlight = static_cast<uint32_t>(active);
		UISystem::Render(*m_Scene, dl, view);

		// ---- Editing
		if (m_Editing) {
			InterfaceGizmo::Options options;
			options.Snap = m_Snap;
			options.Grid = m_Grid ? m_GridSize : 0.0f;
			options.Anchors = m_Anchors;
			options.ClearOnEmpty = true;
			m_Gizmo.Draw(*m_Scene, m_Selection, dl, hovered && !io.MouseDown[ImGuiMouseButton_Middle], options);
			HandleDrop({ io.MousePos.x, io.MousePos.y });
			HandleKeys();
			DrawContextMenu();
		}

		char text[64];
		std::snprintf(text, sizeof(text), "%.0f x %.0f   %.0f%%", device.x, device.y, zoom * 100.0f);
		dl->AddText(ImVec2(origin.x + 10.0f, origin.y + avail.y - ImGui::GetTextLineHeight() - 6.0f), IM_COL32(150, 155, 165, 255), text);
		bool any = false;
		for (auto h : m_Scene->GetAllEntitiesWith<UIElementComponent>()) { (void)h; any = true; break; }
		if (!any) {
			const char* hint = "Drag an element here, or click one on the left";
			const ImVec2 extent = ImGui::CalcTextSize(hint);
			dl->AddText(ImVec2((a.x + b.x - extent.x) * 0.5f, (a.y + b.y - extent.y) * 0.5f), IM_COL32(150, 155, 165, 255), hint);
		}
		dl->PopClipRect();
	}

	void UIEditorPanel::HandleDrop(const glm::vec2& mouse) {
		if (!ImGui::BeginDragDropTarget()) return;
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("UI_ELEMENT_KIND")) CreateAt(*static_cast<const size_t*>(payload->Data), &mouse);
		ImGui::EndDragDropTarget();
	}

	void UIEditorPanel::HandleKeys() {
		if (!ImGui::IsWindowFocused() || ImGui::GetIO().WantTextInput) return;
		const ImGuiIO& io = ImGui::GetIO();
		const float step = io.KeyShift ? 10.0f : 1.0f;
		glm::vec2 move(0.0f);
		if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) move.x -= step;
		if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) move.x += step;
		if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) move.y -= step;
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) move.y += step;
		if (io.KeyCtrl && move.y != 0.0f) MoveInOrder(move.y < 0.0f ? -1 : 1);
		else if (move != glm::vec2(0.0f)) InterfaceGizmo::Nudge(*m_Scene, m_Selection, move);
		if (ImGui::IsKeyPressed(ImGuiKey_F, false) && !io.KeyCtrl) { m_Zoom = 0.0f; m_Pan = glm::vec2(0.0f); }
	}

	void UIEditorPanel::DrawContextMenu() {
		if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
			Entity picked = UISystem::Pick(*m_Scene, { ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y });
			if (picked && !m_Selection.Contains(picked)) m_Selection.Select(picked);
			ImGui::OpenPopup("##uicontext");
		}
		// A double click writes the text right there
		Entity active = m_Selection.GetActive();
		if (IsElement(active) && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && UISystem::Pick(*m_Scene, { ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y }) == active)
			ImGui::OpenPopup("##uitext");
		if (ImGui::BeginPopup("##uitext")) {
			if (IsElement(active)) {
				auto& e = active.GetComponent<UIElementComponent>();
				char buffer[2048];
				strncpy_s(buffer, e.Text.c_str(), _TRUNCATE);
				if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
				if (ImGui::InputTextMultiline("##text", buffer, sizeof(buffer), ImVec2(320.0f, 80.0f), ImGuiInputTextFlags_CtrlEnterForNewLine | ImGuiInputTextFlags_EnterReturnsTrue)) ImGui::CloseCurrentPopup();
				e.Text = buffer;
			}
			ImGui::EndPopup();
		}
		namespace Menu = UI::ContextMenu;
		using UI::Icon;
		bool add = false;
		if (Menu::Begin("##uicontext")) {
			const bool element = InterfaceElements::IsInterface(active);
			if (element) Menu::Header(Icon::Interface, IM_COL32(120, 180, 240, 255), active.GetComponent<TagComponent>().Tag, InterfaceElements::TypeName(active));
			if (Menu::Item(element ? "Add Inside..." : "Add...", Icon::Plus)) add = true;
			if (element) {
				if (Menu::Item("Duplicate", Icon::Duplicate, "Ctrl+D")) m_Operations.DuplicateSelection();
				if (IsElement(active)) {
					Menu::Section("Place");
					if (Menu::Item("Bring Forward", Icon::Up, "Ctrl+Down")) MoveInOrder(1);
					if (Menu::Item("Send Backward", Icon::ChevronDown, "Ctrl+Up")) MoveInOrder(-1);
					if (Menu::BeginSubmenu("Anchor", Icon::Frame)) {
						static const char* names[] = { "Top Left", "Top", "Top Right", "Left", "Center", "Right", "Bottom Left", "Bottom", "Bottom Right", "Stretch" };
						for (int i = 0; i < 10; i++)
							if (ImGui::MenuItem(names[i], nullptr, static_cast<int>(active.GetComponent<UIElementComponent>().Anchor) == i)) InterfaceGizmo::SetAnchorPreset(active, i, ImGui::GetIO().KeyShift);
						ImGui::TextDisabled("Shift: also move there");
						Menu::EndSubmenu();
					}
				}
				ImGui::Separator();
				const bool only = m_Only == static_cast<uint32_t>(active);
				if (Menu::CheckItem("Show Only This", Icon::Eye, only)) m_Only = only ? 0xFFFFFFFFu : static_cast<uint32_t>(active);
				if (Menu::DangerItem("Delete", Icon::Trash, "Del")) m_Operations.DeleteSelectionWithChildren();
			}
			Menu::End();
		}
		if (add) ImGui::OpenPopup("AddInterface");
		if (UI::PickerMenu::Begin("AddInterface")) {
			const auto items = InterfaceElements::Items([&](size_t kind) { if (Entity created = InterfaceElements::Create(*m_Scene, m_Operations, kind, active)) m_Selection.Select(created); });
			UI::PickerMenu::Draw("AddInterface", "Which element?", items);
			UI::PickerMenu::End();
		}
	}

}
