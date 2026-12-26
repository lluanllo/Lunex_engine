#include "stpch.h"
#include "ContextMenu.h"

#include "UI/UICore.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <cmath>

namespace Lunex::UI::ContextMenu {

	namespace {
		constexpr int kStyleVars = 5;
		constexpr int kStyleColors = 5;

		ImU32 U32(const Color& c) { return c.ToImU32(); }
		Color Alpha(Color c, float a) { c.a = a; return c; }

		ImU32 Muted() { return U32(Colors::TextMuted()); }

		void PushMenuStyle() {
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 7.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));
			ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.105f, 0.105f, 0.112f, 0.98f));
			ImGui::PushStyleColor(ImGuiCol_Border, U32(Colors::BorderLight()));
			ImGui::PushStyleColor(ImGuiCol_HeaderHovered, U32(Alpha(Colors::Primary(), 0.22f)));
			ImGui::PushStyleColor(ImGuiCol_HeaderActive, U32(Alpha(Colors::Primary(), 0.35f)));
			ImGui::PushStyleColor(ImGuiCol_Separator, U32(Alpha(Colors::BorderLight(), 0.7f)));
		}

		void PopMenuStyle() {
			ImGui::PopStyleColor(kStyleColors);
			ImGui::PopStyleVar(kStyleVars);
		}

		// Spaces as wide as the icon column (ImGui lays the menu columns out from text widths)
		const char* IconSlot() {
			static std::string slot;
			static float forSize = 0.0f;
			const float size = ImGui::GetFontSize();
			if (size != forSize) {
				const float space = std::max(1.0f, ImGui::CalcTextSize(" ").x);
				slot.assign(static_cast<size_t>(std::ceil(size * 1.15f / space)), ' ');
				forSize = size;
			}
			return slot.c_str();
		}

		// The icon in the column of the item just drawn at `pos`
		void ItemIcon(ImVec2 pos, Icon icon, ImU32 color) {
			const float side = ImGui::GetFontSize() * 0.92f;
			const float y = pos.y + (ImGui::GetTextLineHeight() - side) * 0.5f;
			DrawIcon(ImGui::GetWindowDrawList(), icon, ImVec2(pos.x, y), side, color);
		}
	}

	bool Begin(const char* id) {
		PushMenuStyle();
		if (ImGui::BeginPopup(id)) return true;
		PopMenuStyle();
		return false;
	}

	bool BeginForLastItem(const char* id) {
		PushMenuStyle();
		if (ImGui::BeginPopupContextItem(id)) return true;
		PopMenuStyle();
		return false;
	}

	void End() {
		ImGui::EndPopup();
		PopMenuStyle();
	}

	bool BeginInBar(const char* label) {
		PushMenuStyle();
		if (ImGui::BeginMenu(label)) return true;
		PopMenuStyle();
		return false;
	}

	void EndInBar() {
		ImGui::EndMenu();
		PopMenuStyle();
	}

	void Header(Icon icon, ImU32 color, const std::string& title, const std::string& subtitle) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float line = ImGui::GetTextLineHeight();
		const float badge = line * 2.0f + 4.0f;
		ImVec4 tint = ImGui::ColorConvertU32ToFloat4(color);
		tint.w = 0.18f;
		dl->AddRectFilled(pos, ImVec2(pos.x + badge, pos.y + badge), ImGui::ColorConvertFloat4ToU32(tint), 6.0f);
		const float side = badge * 0.6f;
		DrawIcon(dl, icon, ImVec2(pos.x + (badge - side) * 0.5f, pos.y + (badge - side) * 0.5f), side, color);
		const float textX = pos.x + badge + 10.0f;
		dl->AddText(ImVec2(textX, pos.y + 1.0f), U32(Colors::TextPrimary()), title.c_str());
		dl->AddText(ImVec2(textX, pos.y + line + 3.0f), Muted(), subtitle.c_str());
		const float width = std::max(220.0f, badge + 10.0f + std::max(ImGui::CalcTextSize(title.c_str()).x, ImGui::CalcTextSize(subtitle.c_str()).x) + 8.0f);
		ImGui::Dummy(ImVec2(width, badge));
		ImGui::Separator();
	}

	void Section(const char* label) {
		ImGui::PushStyleColor(ImGuiCol_Text, Muted());
		ImGui::SetWindowFontScale(0.85f);
		ImGui::TextUnformatted(label);
		ImGui::SetWindowFontScale(1.0f);
		ImGui::PopStyleColor();
	}

	bool Item(const char* label, Icon icon, const char* shortcut, bool enabled) {
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const bool pressed = ImGui::MenuItemEx(label, IconSlot(), shortcut, false, enabled);
		ItemIcon(pos, icon, enabled ? U32(Colors::TextPrimary()) : U32(Alpha(Colors::TextMuted(), 0.6f)));
		return pressed;
	}

	bool CheckItem(const char* label, Icon icon, bool checked, const char* shortcut) {
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const bool pressed = ImGui::MenuItemEx(label, IconSlot(), shortcut, checked, true);
		ItemIcon(pos, icon, U32(Colors::TextPrimary()));
		return pressed;
	}

	bool DangerItem(const char* label, Icon icon, const char* shortcut, bool enabled) {
		ImGui::PushStyleColor(ImGuiCol_Text, U32(Colors::Danger()));
		ImGui::PushStyleColor(ImGuiCol_HeaderHovered, U32(Alpha(Colors::Danger(), 0.2f)));
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const bool pressed = ImGui::MenuItemEx(label, IconSlot(), shortcut, false, enabled);
		ItemIcon(pos, icon, enabled ? U32(Colors::Danger()) : U32(Alpha(Colors::Danger(), 0.4f)));
		ImGui::PopStyleColor(2);
		return pressed;
	}

	bool BeginSubmenu(const char* label, Icon icon, bool enabled) {
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const bool open = ImGui::BeginMenuEx(label, IconSlot(), enabled);
		// (when open, the item belongs to the parent window: draw there)
		ImDrawList* dl = open ? ImGui::GetCurrentContext()->CurrentWindow->ParentWindow->DrawList : ImGui::GetWindowDrawList();
		const float side = ImGui::GetFontSize() * 0.92f;
		DrawIcon(dl, icon, ImVec2(pos.x, pos.y + (ImGui::GetTextLineHeight() - side) * 0.5f), side,
			enabled ? U32(Colors::TextPrimary()) : U32(Alpha(Colors::TextMuted(), 0.6f)));
		return open;
	}

	void EndSubmenu() { ImGui::EndMenu(); }

	bool ToolButton(const char* id, Icon icon, const char* tooltip) {
		IconButtonProps props;
		props.Size = 30.0f;
		props.Tooltip = tooltip;
		props.Padding = 0.24f;
		if (!IconButton(id, icon, props)) return false;
		ImGui::CloseCurrentPopup();
		return true;
	}

}
