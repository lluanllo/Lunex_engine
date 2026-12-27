#include "stpch.h"
#include "MessageDialog.h"

#include "UI/Controls/UIButton.h"
#include "UI/Controls/UIText.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <vector>

namespace Lunex::UI {

	int DrawMessageDialog(const char* id, Icon icon, ImU32 color, const std::string& title, const std::string& text,
		const std::string& detail, std::span<const DialogButton> buttons, const std::function<void()>& more) {
		if (!ImGui::IsPopupOpen(id)) ImGui::OpenPopup(id);
		const float unit = ImGui::GetFontSize() / 15.0f;
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSizeConstraints(ImVec2(460.0f * unit, 0.0f), ImVec2(460.0f * unit, FLT_MAX));

		// The look of the editor's menus (a modal takes its rounding and border from the window's)
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 20.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
		ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.105f, 0.105f, 0.112f, 0.98f));
		ImGui::PushStyleColor(ImGuiCol_Border, Colors::BorderLight().ToImU32());
		// No keyboard navigation: Enter would also press whatever it had focused
		const bool open = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavInputs);
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar(3);
		if (!open) return -1;

		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float badge = ImGui::GetTextLineHeight() * 2.0f + 4.0f;
		ImVec4 tint = ImGui::ColorConvertU32ToFloat4(color);
		tint.w = 0.18f;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(pos, ImVec2(pos.x + badge, pos.y + badge), ImGui::ColorConvertFloat4ToU32(tint), 6.0f);
		const float side = badge * 0.6f;
		DrawIcon(dl, icon, ImVec2(pos.x + (badge - side) * 0.5f, pos.y + (badge - side) * 0.5f), side, color);
		ImGui::Dummy(ImVec2(badge, badge));
		ImGui::SameLine(0.0f, 14.0f * unit);

		ImGui::BeginGroup();
		ImGui::SetWindowFontScale(1.2f);
		TextWrapped(title, TextVariant::Primary);
		ImGui::SetWindowFontScale(1.0f);
		TextWrapped(text);
		if (!detail.empty()) TextWrapped(detail, TextVariant::Muted);
		ImGui::EndGroup();
		if (more) { ImGui::Dummy(ImVec2(0.0f, 4.0f * unit)); more(); }
		ImGui::Dummy(ImVec2(0.0f, 10.0f * unit));

		std::vector<float> widths;
		float row = ImGui::GetStyle().ItemSpacing.x * std::max(0.0f, static_cast<float>(buttons.size()) - 1.0f);
		for (const DialogButton& button : buttons) {
			widths.push_back(std::max(110.0f * unit, ImGui::CalcTextSize(button.Label).x + 28.0f * unit));
			row += widths.back();
		}
		ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - row));

		int pressed = -1;
		for (size_t i = 0; i < buttons.size(); i++) {
			if (i > 0) ImGui::SameLine();
			const ButtonVariant variant = buttons[i].Look == DialogButton::Primary ? ButtonVariant::Primary
				: buttons[i].Look == DialogButton::Danger ? ButtonVariant::Danger : ButtonVariant::Default;
			if (Button(buttons[i].Label, variant, ButtonSize::Medium, Size(widths[i], SpacingValues::ButtonHeight * unit)))
				pressed = static_cast<int>(i);
		}

		// Not on the first frame: the key that asked for the dialog is still down
		if (!ImGui::IsWindowAppearing() && !buttons.empty()) {
			if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
				const auto answer = std::find_if(buttons.begin(), buttons.end(), [](const DialogButton& b) { return b.Look != DialogButton::Plain; });
				if (answer != buttons.end()) pressed = static_cast<int>(answer - buttons.begin());
			}
			if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && buttons.back().Look != DialogButton::Danger)
				pressed = static_cast<int>(buttons.size()) - 1;
		}

		if (pressed >= 0) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return pressed;
	}

}
