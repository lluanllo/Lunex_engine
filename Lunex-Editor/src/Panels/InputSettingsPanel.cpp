/**
 * @file InputSettingsPanel.cpp
 * @brief Input Settings: every action of the engine grouped by the place it works in (its
 * scope), with its keys. Click a key to remap it, right click to restore its default or leave it
 * without keys; keys shared with another action of the same place show as a conflict.
 */

#include "stpch.h"
#include "InputSettingsPanel.h"
#include "Editor/Layout/EditorLayouts.h"
#include "Core/Input.h"
#include "Log/Log.h"
#include "UI/Input/ImGuiKeyCodes.h"
#include "UI/Controls/ContextMenu.h"

// Lunex UI Framework
#include "../UI/UICore.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"

#include <imgui.h>
#include <algorithm>
#include <map>

namespace Lunex {

	// ============================================================================
	// PANEL STYLE CONSTANTS
	// ============================================================================
	
	namespace InputSettingsStyle {
		// Colors (blue-tinted dark)
		inline UI::Color BgPanel()         { return UI::Color(0.084f, 0.084f, 0.084f, 0.95f); }
		inline UI::Color KeyBg()           { return UI::Color(0.117f, 0.117f, 0.117f, 1.0f); }
		inline UI::Color KeyText()         { return UI::Colors::Primary(); }
		inline UI::Color CaptureBg()       { return UI::Color(0.177f, 0.177f, 0.177f, 1.0f); }
		inline UI::Color CaptureText()     { return UI::Color(1.0f, 1.0f, 1.0f, 1.0f); }
		inline UI::Color CategoryText()    { return UI::Colors::Primary(); }
		inline UI::Color TableHeader()     { return UI::Color(0.107f, 0.107f, 0.107f, 1.0f); }
	}

	// ============================================================================
	// MAIN RENDER
	// ============================================================================

	void InputSettingsPanel::OnImGuiRender() {
		if (!m_Open) return;

		using namespace UI;

		// Window setup
		ImGui::SetNextWindowSize(ImVec2(950, 700), ImGuiCond_FirstUseEver);
		CenterNextWindow();
		
		// Window styling
		ScopedStyle windowStyles1({
			{ImGuiStyleVar_WindowPadding, ImVec2(15, 15)},
			{ImGuiStyleVar_ItemSpacing, ImVec2(8, 8)}
		});
		ScopedStyle windowStyles2({
			{ImGuiStyleVar_FrameRounding, 4.0f},
			{ImGuiStyleVar_GrabRounding, 4.0f}
		});
		
		EditorLayouts::Place("Input Settings");
		if (BeginPanel("Input Settings", &m_Open, ImGuiWindowFlags_NoCollapse)) {
			// Header
			Heading("Keyboard Shortcuts Configuration", 1);
			AddSpacing(SpacingValues::SM);
			TextStyled("Click on any key binding to remap it. Changes are saved when you click 'Save'.", TextVariant::Muted);
			
			AddSpacing(SpacingValues::MD);
			Separator();
			AddSpacing(SpacingValues::MD);

			// Toolbar
			DrawToolbar();

			AddSpacing(SpacingValues::MD);
			Separator();
			AddSpacing(SpacingValues::MD);

			// Action list
			RenderActionList();

			// Confirm reset dialog
			RenderConfirmDialog();
		}
		EndPanel();
	}

	// ============================================================================
	// TOOLBAR
	// ============================================================================

	void InputSettingsPanel::DrawToolbar() {
		using namespace UI;

		// Save button
		if (Button("Save", ButtonVariant::Success, ButtonSize::Medium, Size(110, 0))) {
			SaveBindings();
		}
		if (IsItemHovered()) {
			SetTooltip("Save all changes to disk");
		}

		SameLine();

		// Load button
		if (Button("Load", ButtonVariant::Default, ButtonSize::Medium, Size(110, 0))) {
			LoadBindings();
		}
		if (IsItemHovered()) {
			SetTooltip("Reload from disk (discards unsaved changes)");
		}

		SameLine();

		// Reset button
		if (Button("Reset to Defaults", ButtonVariant::Warning, ButtonSize::Medium, Size(160, 0))) {
			m_ShowConfirmReset = true;
		}
		if (IsItemHovered()) {
			SetTooltip("Reset all shortcuts to default values");
		}

		SameLine();
		AddSpacing(SpacingValues::LG);
		SameLine();

		// Search box
		ImGui::SetNextItemWidth(280.0f);
		ScopedStyle searchStyle(ImGuiStyleVar_FramePadding, ImVec2(10, 6));
		InputText("##Search", m_SearchBuffer, sizeof(m_SearchBuffer), "Search actions...");
	}

	// ============================================================================
	// ACTION LIST
	// ============================================================================

	void InputSettingsPanel::RenderActionList() {
		using namespace UI;

		auto& registry = InputManager::Get().GetRegistry();
		auto& keyMap = InputManager::Get().GetKeyMap();

		// Child window for list
		ScopedColor childBg(ImGuiCol_ChildBg, InputSettingsStyle::BgPanel());
		
		if (BeginChild("ActionList", Size(0, -50), true, ImGuiWindowFlags_HorizontalScrollbar)) {
			
			// Table
			if (ImGui::BeginTable("ActionTable", 3, 
				ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | 
				ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_HighlightHoveredColumn))
			{
				// Columns setup
				ImGui::TableSetupColumn("Action Name", ImGuiTableColumnFlags_WidthFixed, 350.0f);
				ImGui::TableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthFixed, 220.0f);
				ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
				ImGui::TableSetupScrollFreeze(0, 1);

				// Header
				{
					ScopedColor headerBg(ImGuiCol_TableHeaderBg, InputSettingsStyle::TableHeader());
					ImGui::TableHeadersRow();
				}

				// Filter and group actions
				std::string searchTerm(m_SearchBuffer);
				std::transform(searchTerm.begin(), searchTerm.end(), searchTerm.begin(), ::tolower);

				std::map<std::string, std::vector<std::pair<std::string, Ref<Action>>>> groupedActions;
				
				for (const auto& [actionName, action] : registry.GetAllActions()) {
					// Apply search filter
					if (!searchTerm.empty()) {
						std::string lowerActionName = actionName;
						std::transform(lowerActionName.begin(), lowerActionName.end(), lowerActionName.begin(), ::tolower);
						std::string lowerDesc = action->GetDescription();
						std::transform(lowerDesc.begin(), lowerDesc.end(), lowerDesc.begin(), ::tolower);

						if (lowerActionName.find(searchTerm) == std::string::npos &&
							lowerDesc.find(searchTerm) == std::string::npos) {
							continue;
						}
					}

					// Grouped by the place the action works in; Global first
					const std::string category = action->GetScope() == InputScope::Global ? " Global" : action->GetScope();
					groupedActions[category].push_back({actionName, action});
				}

				// Render grouped actions (sorted by name inside a group)
				for (auto& [category, actions] : groupedActions) {
					std::sort(actions.begin(), actions.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
					// Category header row
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					
					{
						ScopedColor categoryColor(ImGuiCol_Text, InputSettingsStyle::CategoryText());
						ImGui::SetWindowFontScale(1.1f);
						Text("%s", category.c_str() + (category[0] == ' ' ? 1 : 0));
						ImGui::SetWindowFontScale(1.0f);
					}

					// Action rows
					for (const auto& [actionName, action] : actions) {
						ScopedID actionID(actionName);
						ImGui::TableNextRow();

						// Column 0: Action name
						ImGui::TableNextColumn();
						Indent(15.0f);
						TextStyled(actionName, TextVariant::Primary);
						Unindent(15.0f);

						// Column 1: Key binding (clickable)
						ImGui::TableNextColumn();
						RenderKeyBindingCell(actionName, action);

						// Column 2: Description
						ImGui::TableNextColumn();
						TextStyled(action->GetDescription(), TextVariant::Muted);
					}
				}

				ImGui::EndTable();
			}
		}
		EndChild();

		// Footer
		AddSpacing(SpacingValues::SM);
		Separator();
		AddSpacing(SpacingValues::SM);
		
		TextStyled(
			"Total: " + std::to_string(registry.GetActionCount()) + " actions  |  " +
			std::to_string(keyMap.GetBindingCount()) + " bindings  |  Right click a key: default / no key  |  A place's own keys win over Global ones",
			TextVariant::Muted
		);
	}

	// ============================================================================
	// KEY BINDING CELL
	// ============================================================================

	void InputSettingsPanel::RenderKeyBindingCell(const std::string& actionName, Ref<Action> action) {
		using namespace UI;

		bool isCapturing = (m_IsRemapping && m_RemapActionName == actionName);
		std::string bindingText = GetKeyNameForAction(actionName);
		
		// Determine display state
		std::string displayText;
		Color buttonColor;
		Color textColor;
		
		if (isCapturing) {
			displayText = "...";
			buttonColor = InputSettingsStyle::CaptureBg();
			textColor = InputSettingsStyle::CaptureText();
		}
		else if (bindingText.empty()) {
			displayText = "(Unbound)";
			buttonColor = InputSettingsStyle::KeyBg();
			textColor = Colors::TextMuted();
		}
		else {
			displayText = bindingText;
			buttonColor = InputSettingsStyle::KeyBg();
			textColor = InputSettingsStyle::KeyText();
		}
		const std::vector<std::string> conflicts = InputManager::Get().GetConflicts(actionName);
		if (!conflicts.empty() && !isCapturing) textColor = Colors::Warning();

		// Render button or static text
		if (action->IsRemappable()) {
			ScopedColor btnColors({
				{ImGuiCol_Button, buttonColor},
				{ImGuiCol_ButtonHovered, Colors::Primary()},
				{ImGuiCol_Text, textColor}
			});
			
			ScopedStyle btnStylePadding(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
			ScopedStyle btnStyleRounding(ImGuiStyleVar_FrameRounding, 3.0f);
			
			if (Button(displayText, ButtonVariant::Default, ButtonSize::Medium, Size(-1, 0))) {
				BeginRemap(actionName);
			}
			
			if (IsItemHovered()) {
				std::string tip = "Click to remap, right click for more";
				for (const std::string& other : conflicts) tip += "\nSame key as " + other;
				SetTooltip(tip.c_str());
			}
			if (UI::ContextMenu::BeginForLastItem("##BindingMenu")) {
				if (UI::ContextMenu::Item("Reset to default", UI::Icon::Undo)) InputManager::Get().ResetAction(actionName);
				if (UI::ContextMenu::Item("No key", UI::Icon::Close)) InputManager::Get().ClearKeys(actionName);
				UI::ContextMenu::End();
			}

			// Key capture logic
			if (isCapturing) {
				CaptureKeyPress(actionName);
			}
		}
		else {
			// Non-remappable
			TextStyled(bindingText + " (Fixed)", TextVariant::Muted);
		}
	}

	// ============================================================================
	// KEY CAPTURE
	// ============================================================================

	void InputSettingsPanel::CaptureKeyPress(const std::string& actionName) {
		// Escape alone cancels; a modifier alone waits for the key it modifies
		for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key++) {
			const ImGuiKey imguiKey = static_cast<ImGuiKey>(key);
			if (UI::IsModifierKey(imguiKey) || !ImGui::IsKeyPressed(imguiKey, false)) continue;
			const uint8_t modifiers = UI::HeldModifiers();
			if (imguiKey == ImGuiKey_Escape && modifiers == KeyModifiers::None) { CancelRemap(); return; }
			if (const std::optional<KeyCode> captured = UI::ToKeyCode(imguiKey)) ApplyRemap(actionName, *captured, modifiers);
			return;
		}
	}

	// ============================================================================
	// CONFIRM DIALOG
	// ============================================================================

	void InputSettingsPanel::RenderConfirmDialog() {
		if (!m_ShowConfirmReset) return;

		using namespace UI;

		OpenPopup("Confirm Reset");

		ImGui::SetNextWindowSize(ImVec2(500, 200), ImGuiCond_Always);
		CenterNextWindow();
		
		ScopedStyle modalPadding(ImGuiStyleVar_WindowPadding, ImVec2(20, 20));
		
		if (BeginModal("Confirm Reset", nullptr, Size(500, 200), ImGuiWindowFlags_NoResize)) {
			{
				ScopedColor warningColor(ImGuiCol_Text, Colors::Warning());
				Heading("Reset to Default Bindings", 2);
			}
			
			AddSpacing(SpacingValues::SM);
			Separator();
			AddSpacing(SpacingValues::MD);

			UI::TextWrapped("Are you sure you want to reset all keyboard shortcuts to their default values?");
			AddSpacing(SpacingValues::SM);
			UI::TextWrapped("This action cannot be undone. All your custom bindings will be lost.", TextVariant::Muted);
			
			AddSpacing(SpacingValues::LG);
			Separator();
			AddSpacing(SpacingValues::MD);

			// Centered buttons
			float buttonWidth = 150.0f;
			float spacing = 10.0f;
			float totalWidth = buttonWidth * 2 + spacing;
			ImGui::SetCursorPosX((ImGui::GetWindowWidth() - totalWidth) * 0.5f);

			if (Button("Yes, Reset", ButtonVariant::Danger, ButtonSize::Medium, Size(buttonWidth, 0))) {
				ResetToDefaults();
				m_ShowConfirmReset = false;
				ImGui::CloseCurrentPopup();
			}

			SameLine(0, spacing);

			if (Button("Cancel", ButtonVariant::Default, ButtonSize::Medium, Size(buttonWidth, 0)) || 
				ImGui::IsKeyPressed(ImGuiKey_Escape)) {
				m_ShowConfirmReset = false;
				ImGui::CloseCurrentPopup();
			}

			EndModal();
		}
	}
	
	// ============================================================================
	// REMAP OPERATIONS
	// ============================================================================

	void InputSettingsPanel::BeginRemap(const std::string& actionName) {
		m_IsRemapping = true;
		m_RemapActionName = actionName;
	}

	void InputSettingsPanel::CancelRemap() {
		m_IsRemapping = false;
		m_RemapActionName.clear();
	}

	void InputSettingsPanel::ApplyRemap(const std::string& actionName, KeyCode key, uint8_t modifiers) {
		InputManager::Get().SetKey(actionName, { key, modifiers });

		LNX_LOG_INFO("Remapped '{0}' to {1}", actionName, 
			KeyBinding(key, modifiers, "").ToString());

		// Stop capturing
		m_IsRemapping = false;
		m_RemapActionName.clear();
	}

	// ============================================================================
	// PERSISTENCE
	// ============================================================================

	void InputSettingsPanel::ResetToDefaults() {
		InputManager::Get().ResetToDefaults();
		LNX_LOG_INFO("Reset input bindings to defaults");
	}

	void InputSettingsPanel::SaveBindings() {
		if (InputManager::Get().SaveBindings()) {
			LNX_LOG_INFO("Saved input bindings globally");
		}
		else {
			LNX_LOG_ERROR("Failed to save input bindings");
		}
	}

	void InputSettingsPanel::LoadBindings() {
		if (InputManager::Get().LoadBindings()) {
			LNX_LOG_INFO("Loaded input bindings globally");
		}
		else {
			LNX_LOG_ERROR("Failed to load input bindings");
		}
	}

	std::string InputSettingsPanel::GetKeyNameForAction(const std::string& actionName) {
		std::vector<KeyBinding> bindings = InputManager::Get().GetKeyMap().GetBindingsFor(actionName);
		std::sort(bindings.begin(), bindings.end(), [](const KeyBinding& a, const KeyBinding& b) {
			return a.Modifiers != b.Modifiers ? a.Modifiers < b.Modifiers : a.Key < b.Key;
		});
		std::string text;
		for (const KeyBinding& binding : bindings) text += (text.empty() ? "" : ", ") + binding.ToString();
		return text;
	}

} // namespace Lunex
