#pragma once

/**
 * @file UiDriver.h
 * @brief Plays a UI test script in the editor, as a person would: it moves the mouse, clicks
 * widgets by their label, drags in the viewport, presses keys and takes pictures of the window.
 * The input is simulated inside the editor (ImGui events, Lunex events and Input queries), so
 * nothing outside the editor's window is touched.
 *
 *   LUNEX_UITEST=<script>        the test (commands below, one per line, # comments)
 *   LUNEX_UITEST_OUT=<folder>    where it writes uitest.log (PASS / FAIL lines) and the pictures
 *   LUNEX_UITEST_AUTOSAVE=<s>    scene autosave (every s seconds) and recovery on, that tests have off
 *
 * Commands ("..." quoted strings; a label matches the whole label, its visible part before ##,
 * or, starting with ~, any part of it; "in" limits it to windows whose name contains the text):
 *   scene <path>                     open a scene, relative to the assets
 *   import <file> [<file>...]        as if these models (or a .lxplugin) were dropped on the viewport
 *   select "<entity name>"           select an entity
 *   play | simulate | stop | pause
 *   wait <seconds> | frames <n>
 *   click | rclick | dclick | hover "<label>" [in "<window>"]
 *   click-at | rclick-at | hover-at "<window>" <fx> <fy>       fx, fy in 0..1 of the window
 *   click-px | rclick-px | hover-px <x> <y>                    pixels of the editor window
 *   drag-at "<window>" <fx0> <fy0> <fx1> <fy1> [left|right|middle] [<steps>]
 *   drag-px <x0> <y0> <x1> <y1> [left|right|middle] [<steps>]
 *   take-px <x0> <y0> <x1> <y1> [<steps>]                       a left drag that keeps the button down
 *   carry-px <x> <y> [<steps>] | let-go                        moves on with it; releases it
 *   scroll-px <x> <y> <notches>      mouse wheel there (negative: down)
 *   key <keys>                       Ctrl+Shift+A, Tab, Escape, F5... (pressed and released)
 *   hold <key> | release <key>
 *   pad <button>                     gamepad button (A, B, Up, Start...), pressed and released
 *   type "<text>"
 *   expect | expect-not "<label>" [in "<window>"]
 *   shot <name>                      picture of the editor window (<name>.bmp)
 *   picture <name> [w h] [frames]    picture of the scene alone (<name>.png)
 *   camera ex ey ez tx ty tz [fov]   puts the camera of the editor at e, looking at t
 *   log "<text>"
 *   quit
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class UiDriver {
	public:
		bool Load();
		bool IsActive() const { return m_Active; }

		std::function<void(const std::filesystem::path&)> OnOpenScene;
		std::function<void(const std::filesystem::path&)> OnSaveProjectAs;   // where the dialog of the system would ask
		std::function<void(const std::vector<std::filesystem::path>&)> OnImport;
		std::function<bool(const std::string&)> OnSelect;   // false: no entity with that name
		std::function<void(const std::filesystem::path&, const glm::ivec2&, int)> OnPicture;
		std::function<bool()> IsTakingPicture;
		std::function<void(const glm::vec3&, const glm::vec3&, float)> OnCamera;   // eye, target, field of view (0: as it is)
		std::function<void()> OnPlay, OnSimulate, OnStop, OnPause, OnFinished;
		std::function<bool()> IsReady;                       // the project is open

	private:
		struct Command {
			std::string Name;
			std::vector<std::string> Args;
			int Line = 0;
		};

		void Step();             // before ImGui reads the input of a frame
		bool Run(Command& command);   // true when done
		void Result(bool pass, const std::string& text);
		void Log(const std::string& text);

		bool m_Active = false, m_Finished = false;
		std::filesystem::path m_Output;
		std::ofstream m_Log;
		std::vector<Command> m_Commands;
		size_t m_Next = 0;
		int m_Phase = 0, m_Frames = 0, m_Passed = 0, m_Failed = 0;
		bool m_InPicture = false;
		float m_Wait = 0.0f;
		double m_Last = 0.0;
		float m_X = 0.0f, m_Y = 0.0f;              // cursor, screen pixels
		float m_X0 = 0.0f, m_Y0 = 0.0f, m_X1 = 0.0f, m_Y1 = 0.0f;   // a drag
		std::vector<std::string> m_Keys;           // of the key being pressed
	};

}
