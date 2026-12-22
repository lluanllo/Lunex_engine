#pragma once

/**
 * @file GameWindow.h
 * @brief The window options a running game changes: the "Window.*" paths of GameSettings.
 *
 *   Window.Mode             "Windowed" or "Fullscreen" (0 / 1 also set it)
 *   Window.Width, .Height   the window's size, made smaller when it does not fit on the screen. In
 *                           full screen, the screen's mode of that size once the game chose one
 *                           (the desktop's when it chose none, or the screen lacks it)
 *   Window.VSync            0 / 1
 *   Window.FrameRateLimit   frames per second, 0: no limit (10 to 1000)
 *   Read only: Window.Available (1 in a game, 0 in the editor), Window.DesktopWidth, .DesktopHeight,
 *   Window.Resolutions ("1280x720 1920x1080": what the screen can show)
 *
 * The values live here and the runtime applies them once per frame (TakeChange). In the editor they
 * are kept so that an options menu can be tried in Play, but no window changes.
 */

#include "Project/Settings/SettingsAccess.h"

#include <string>
#include <utility>
#include <vector>

namespace Lunex::GameWindow {

	struct State {
		bool Fullscreen = false;
		int Width = 1280, Height = 720;
		bool SizeChosen = false;     // by the game or the player, not the project's default
		bool VSync = false;
		int FrameRateLimit = 0;
	};

	struct Screen {
		int Width = 0, Height = 0;                       // the desktop's
		std::vector<std::pair<int, int>> Resolutions;    // smallest first
	};

	struct Change {
		State Now;
		bool Geometry = false;       // mode or size
	};

	// The values a game starts with; `available`: there is a window that follows them
	void Begin(const State& state, const Screen& screen, bool available);
	const State& Current();
	// What changed since the last call (false: nothing)
	bool TakeChange(Change& out);
	// The same as setting Window.Mode
	void SetFullscreen(bool fullscreen);

	bool Owns(const std::string& path);              // starts with "Window."
	bool CanSet(const std::string& path);
	bool Get(const std::string& path, SettingValue& out);
	bool Set(const std::string& path, const SettingValue& value);

	// The primary monitor (GameWindowScreen.cpp)
	Screen QueryScreen();
	// width x height made smaller, with its proportions, until it takes at most 90 % of the area
	std::pair<int, int> FitSize(int width, int height, int areaWidth, int areaHeight);

}
