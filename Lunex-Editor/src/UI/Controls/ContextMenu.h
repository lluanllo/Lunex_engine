#pragma once

/**
 * @file ContextMenu.h
 * @brief The look of the editor's right-click menus: a rounded padded popup, a header with what
 * the menu acts on, sections, items with a vector icon column and their shortcut, submenus,
 * destructive items in red, and a row of quick tool buttons. Viewport and hierarchy use it.
 */

#include "UI/Icons/Icons.h"

#include <string>

namespace Lunex::UI::ContextMenu {

	// ImGui::BeginPopup with the menu style; End only when it returned true
	bool Begin(const char* id);
	// Opened by a right click on the last ImGui item (ImGui::BeginPopupContextItem, which needs `id` for items without one)
	bool BeginForLastItem(const char* id = nullptr);
	void End();
	// One of a menu bar, with the same look; EndInBar only when it returned true
	bool BeginInBar(const char* label);
	void EndInBar();

	// What the menu acts on: icon on a tinted badge, a title and a muted line under it
	void Header(Icon icon, ImU32 color, const std::string& title, const std::string& subtitle);
	// Small muted label starting a group of items
	void Section(const char* label);

	bool Item(const char* label, Icon icon, const char* shortcut = nullptr, bool enabled = true);
	// An option that is on or off
	bool CheckItem(const char* label, Icon icon, bool checked, const char* shortcut = nullptr);
	// Destructive (red)
	bool DangerItem(const char* label, Icon icon, const char* shortcut = nullptr, bool enabled = true);
	bool BeginSubmenu(const char* label, Icon icon, bool enabled = true);
	void EndSubmenu();

	// Square buttons in a row (call ImGui::SameLine between them); pressing one closes the menu
	bool ToolButton(const char* id, Icon icon, const char* tooltip);

}
