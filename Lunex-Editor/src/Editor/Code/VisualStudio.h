#pragma once

/**
 * @file VisualStudio.h
 * @brief The code of the project in Visual Studio: opens its solution (Editor/Code/CodeWorkspace) at a file and a line,
 * in the window that already has it when there is one, and attaches the debugger to this editor. What is asked is done
 * on a thread of its own: Visual Studio takes seconds to start and to answer.
 */

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::VisualStudio {

	struct Install {
		std::string Name;                 // "Visual Studio Community 2026"
		int Major = 0;                    // 18 = 2026, 17 = 2022
		std::filesystem::path Program;    // devenv.exe
	};

	// The ones of this computer, newest first
	const std::vector<Install>& Installed();
	// The one used: the chosen one, else the newest. Null when there is none
	const Install* Current();
	// Saved for this user, for every project. 0: the newest
	void Choose(int major);

	// The solution of the project at this file (line 0: only the file). An empty file: the solution alone.
	// false: there is no Visual Studio, nothing was done
	bool Open(const std::filesystem::path& file = {}, int line = 0);
	// Its debugger attached to this editor: breakpoints of the scripts and plugins work while playing
	bool Debug();

	// Before the editor ends
	void Shutdown();

}
