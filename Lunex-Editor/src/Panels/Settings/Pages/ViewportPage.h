#pragma once

/**
 * @file ViewportPage.h
 * @brief Settings page "Viewport": the editor grid and the collider overlays (not part of the game).
 */

#include "Panels/Settings/SettingsPage.h"

namespace Lunex {

	class ViewportPage final : public SettingsPage {
	public:
		const char* GetName() const override { return "Viewport"; }
		const char* GetTooltip() const override { return "Viewport: editor grid and overlays"; }
		UI::Icon GetIcon() const override { return UI::Icon::Grid; }
		void Draw(const SettingsContext& context) override;
	};

}
