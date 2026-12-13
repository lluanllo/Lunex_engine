#pragma once

/**
 * @file RenderPage.h
 * @brief Settings page "Render": the render engine and graphics API, quality, performance, anti-aliasing, camera effects
 * (motion blur, god rays) and color management (both renderers).
 */

#include "Panels/Settings/SettingsPage.h"

namespace Lunex {

	class RenderPage final : public SettingsPage {
	public:
		const char* GetName() const override { return "Render"; }
		const char* GetTooltip() const override { return "Render: engine, graphics API, quality, performance, color management"; }
		UI::Icon GetIcon() const override { return UI::Icon::Render; }
		void Draw(const SettingsContext& context) override;
	};

}
