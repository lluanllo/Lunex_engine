#pragma once

/**
 * @file SettingsPage.h
 * @brief One page of the Settings panel (a tab of its icon column): Render, Path Tracing,
 * Raster, World, Physics, Viewport. A new page is a new class added in SettingsPanel's
 * constructor; nothing else changes.
 */

#include "UI/Icons/Icons.h"

#include <filesystem>
#include <functional>

namespace Lunex {

	struct OverlayPreferences;
	struct FramePacingPreferences;

	// What the pages reach outside the engine's own settings
	struct ViewportSettings;

	struct SettingsContext {
		OverlayPreferences* Overlays = nullptr;              // collider overlays (Viewport page)
		FramePacingPreferences* Pacing = nullptr;            // frames per second of the editor (Viewport page)
		std::function<void(bool)> OnGraphicsAPISwitch;       // true = Vulkan: relaunch on the other API
		std::function<void(const std::filesystem::path&)> OnOpenScene;
		std::function<void()> OnOpenWorldNodes;              // node editor of the World
		ViewportSettings* Viewport = nullptr;                // how the viewport draws (Render page)
	};

	class SettingsPage {
	public:
		virtual ~SettingsPage() = default;

		virtual const char* GetName() const = 0;
		virtual const char* GetTooltip() const = 0;
		virtual UI::Icon GetIcon() const = 0;
		virtual void Draw(const SettingsContext& context) = 0;
	};

}
