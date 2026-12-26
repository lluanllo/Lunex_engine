#pragma once

/**
 * @file PickerMenu.h
 * @brief The menu that creates or adds something: a search box, the categories at the left, and what
 * there is with its icon and what it is for. Entities, components and assets are created with it.
 *
 * It is drawn inside an open popup. Typing searches everything, the arrows move, Enter picks, and what was
 * picked last comes first the next time.
 */

#include "UI/Icons/Icons.h"

#include <functional>
#include <optional>
#include <span>
#include <string>

namespace Lunex::UI {

	struct PickerItem {
		std::string Category;
		std::string Name;
		std::string Help;                 // one line under the name
		Icon Symbol = Icon::File;
		ImU32 Color = IM_COL32(220, 220, 220, 255);
		std::function<void()> Pick;
		const char* Shortcut = nullptr;
		bool Enabled = true;
		std::optional<bool> Checked = {};   // what is on or off instead of created
		std::function<void(ImDrawList*, ImVec2, float, ImU32)> DrawSymbol = {};   // instead of Symbol
	};

	namespace PickerMenu {
		// Popup with its look; End only when it returned true. Centered: in the middle of the editor, not at the mouse
		bool Begin(const char* popup, bool centered = false);
		void End();
		// `id` remembers the recent ones. True the frame one is picked (its Pick was called, the popup closes).
		// The items of a category have to be together
		bool Draw(const char* id, const char* hint, std::span<const PickerItem> items);
	}

}
