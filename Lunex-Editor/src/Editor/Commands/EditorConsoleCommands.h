#pragma once

/**
 * @file EditorConsoleCommands.h
 * @brief The commands typed in the editor console: scenes (load / save / new / play / stop,
 * list entities), projects, the asset database and quick stats.
 */

#include <functional>

namespace Lunex {

	class ConsolePanel;
	class SceneSession;
	class ProjectController;

	namespace EditorConsoleCommands {

		// newProject: opens the project creation (the launcher)
		void Register(ConsolePanel& console, SceneSession& scenes, ProjectController& projects, std::function<void()> newProject);

	}

}
