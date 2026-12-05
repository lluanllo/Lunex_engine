#pragma once

/**
 * @file Shortcuts.h
 * @brief Named, remappable shortcuts for immediate mode panels.
 *
 * A panel registers its keys as polled actions (PanelShortcuts), reports its scope while it
 * draws and asks whether a shortcut was pressed this frame:
 *
 *   Shortcuts::ActivateIfFocused(ShortcutScope::Timeline);
 *   if (Shortcuts::Pressed("Timeline.TogglePlay")) playing = !playing;
 *
 * Pressed follows the user's bindings (Input Settings), wants exactly the bound modifiers,
 * ignores keys while a text field has the keyboard and respects the scope rules of InputManager.
 */

#include <string>

namespace Lunex::Shortcuts {

	void Activate(const std::string& scope);
	// The current window (or a child of it) has the focus
	void ActivateIfFocused(const std::string& scope);

	// A key of the action went down this frame (repeat: also its auto-repeat)
	bool Pressed(const std::string& action, bool repeat = false);

	// "Ctrl+S" (the first key of the action) for menus and tooltips; empty without keys
	std::string Label(const std::string& action);

}
