#pragma once

/**
 * @file GameSettings.h
 * @brief Project settings as a running game changes them, by path (SettingsAccess): C++ scripts
 * ("Lunex.Settings") and blueprints both go through here.
 *
 * What a game changes goes back when it stops (PlayChanges::Undo): the project autosave must not
 * keep a game's changes.
 */

#include "Project/Settings/SettingsAccess.h"

#include <string>

namespace Lunex::GameSettings {

	// False when no option has that path. "Render.Engine" is the engine that draws the game:
	// "Rasterizer" or "PathTracer" (or 0 / 1). Read only: "Render.FrameGenerationAvailable" (DLSS
	// Frame Generation runs in this game, here) and "Render.PresentedFps" (rendered + generated);
	// "Build.Configuration" ("Editor", "Development", "Shipping"), "Build.Profile", "Build.Platform",
	// "Build.IsShipping", "Build.IsGame" (BuildProfile.h)
	bool Get(const std::string& path, SettingValue& out);
	bool Set(const std::string& path, const SettingValue& value);

	// The game stopped: every option it changed takes back the value it had before
	void Undo();

}
