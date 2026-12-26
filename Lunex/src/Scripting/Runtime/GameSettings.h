#pragma once

/**
 * @file GameSettings.h
 * @brief Project settings as a running game changes them, by path (SettingsAccess): C++ scripts
 * ("Lunex.Settings") and blueprints both go through here.
 *
 * What a game changes goes back when its scene ends (PlayChanges::Undo): the project autosave must
 * not keep a game's changes. Two exceptions in a game: the window ("Window.*", GameWindow.h) and the
 * options the player saved (GameOptions.h).
 */

#include "Project/Settings/SettingsAccess.h"

#include <string>

namespace Lunex::GameSettings {

	// False when no option has that path. "Render.Engine" is the engine that draws the game:
	// "Rasterizer" or "PathTracer" (or 0 / 1). Read only: "Render.FrameGenerationAvailable" (DLSS
	// Frame Generation runs in this game, here) and "Render.PresentedFps" (rendered + generated);
	// "Build.Configuration" ("Editor", "Development", "Shipping"), "Build.Profile", "Build.Platform",
	// "Build.IsShipping", "Build.IsGame" (BuildProfile.h). "User.<name>": a value of the game's own
	// (GameOptions.h)
	bool Get(const std::string& path, SettingValue& out);
	bool Set(const std::string& path, const SettingValue& value);
	// Has a value a game may change (not the read only ones)
	bool CanSet(const std::string& path);

	// The scene stopped: every option it changed takes back the value it had before
	void Undo();
	// The value an option had before the game changed it (false: it did not)
	bool GetOriginal(const std::string& path, SettingValue& out);
	// What a game (not the editor) set so far stays: Undo no longer touches it
	void Accept(const std::string& path);
	// The game starts: what the build and the player's options set is what it goes back to
	void AcceptAll();

}
