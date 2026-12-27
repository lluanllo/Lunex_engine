#pragma once

/**
 * @file CodeWorkspace.h
 * @brief The Visual Studio solution of the open project, next to its project file: scripts, plugins and shaders in
 * their folders, with what IntelliSense needs. Building it compiles what has changed and checks the shaders
 * (Editor/Code/CodeCheck), so what is wrong is in the Error List; F5 starts the editor with the project. Works in
 * Visual Studio 2022 and 2026. The files are generated: they are not kept with the project.
 */

#include <filesystem>

namespace Lunex::CodeWorkspace {

	// Written when something of it has changed. Returns the solution, empty when it could not be written
	std::filesystem::path Write();

}
