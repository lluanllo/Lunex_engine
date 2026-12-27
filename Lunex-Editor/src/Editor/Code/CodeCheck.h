#pragma once

/**
 * @file CodeCheck.h
 * @brief Lunex-Editor --check-code <project.lunex> [--all]: compiles the scripts and the plugins of a project that have
 * changed (all of them with --all) and checks its shaders, without a window. What is wrong is printed as compilers do,
 * "file(line): error: text": the Build of the Visual Studio solution (Editor/Code/CodeWorkspace) runs it.
 */

namespace Lunex::CodeCheck {

	bool IsCommandLineRequest(int argc, char** argv);
	// Returns the exit code of the process: 0 when all of it is right
	int RunFromCommandLine(int argc, char** argv);

}
