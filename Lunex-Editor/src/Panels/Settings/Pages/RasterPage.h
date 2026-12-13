#pragma once

/**
 * @file RasterPage.h
 * @brief Settings page "Raster": the options of the rasterizer: ambient occlusion, screen effects and shadows.
 */

#include "Panels/Settings/SettingsPage.h"

namespace Lunex {

	class RasterPage final : public SettingsPage {
	public:
		const char* GetName() const override { return "Raster"; }
		const char* GetTooltip() const override { return "Raster: ambient occlusion, post-process effects, shadows"; }
		UI::Icon GetIcon() const override { return UI::Icon::Raster; }
		void Draw(const SettingsContext& context) override;
	};

}
