/**
 * @file PropertyCard.h
 * @brief The collapsible card of the properties editors: a header bar (accent strip, arrow,
 * icon, title, optional menu dots) over a boxed body. Used by the Properties panel (one card
 * per component) and the Settings panel (one per group of options), so both look the same.
 *
 *   if (UI::BeginPropertyCard("Bloom", { .Symbol = UI::Icon::EntitySun })) {
 *       ...fields...
 *       UI::EndPropertyCard();
 *   }
 */

#pragma once

#include "../UICore.h"
#include "../Icons/Icons.h"

#include <functional>
#include <optional>

namespace Lunex::UI {

	struct PropertyCardOptions {
		std::optional<UI::Icon> Symbol;                                 // vector icon, or
		std::function<void(ImDrawList*, ImVec2, float, ImU32)> DrawIcon;   // a custom one (pos, size, color)
		Color Tint = Color(0.0f, 0.0f, 0.0f, 0.0f);                    // accent strip and icon color (none: muted)
		bool DefaultOpen = true;
		int ForceOpen = -1;                                             // 0 / 1: collapse / expand now
		bool MenuButton = false;                                        // "..." at the right: see MenuClicked
	};

	struct PropertyCardState {
		bool Open = false;
		bool MenuClicked = false;   // dots clicked or header right-clicked
		explicit operator bool() const { return Open; }
	};

	// Call EndPropertyCard only when the card is open
	PropertyCardState BeginPropertyCard(const char* title, const PropertyCardOptions& options = {});
	void EndPropertyCard();

}
