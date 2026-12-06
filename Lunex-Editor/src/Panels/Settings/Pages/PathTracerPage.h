#pragma once

/**
 * @file PathTracerPage.h
 * @brief Settings page "Path Tracing": the options of the path tracer.
 */

#include "Panels/Settings/SettingsPage.h"

namespace Lunex {

	class PathTracerPage final : public SettingsPage {
	public:
		const char* GetName() const override { return "Path Tracing"; }
		const char* GetTooltip() const override { return "Path Tracing: bounces, sampling, radiance cache, caustics, denoise"; }
		UI::Icon GetIcon() const override { return UI::Icon::RayTracing; }
		void Draw(const SettingsContext& context) override;
	};

}
