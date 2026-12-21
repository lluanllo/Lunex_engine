#pragma once

/**
 * @file GameExporter.h
 * @brief Compile Project: a Lunex project into a game folder that runs on its own.
 *
 * The folder gets:
 *   <Game>.exe       the Lunex runtime, renamed (opens a window with only the game)
 *   <Game>.lnxpak    the asset pack: project, scenes, materials, meshes, textures, sounds,
 *                    blueprints, the compiled script DLLs and the engine shaders and fonts
 *   *.dll            what the runtime needs next to it (Assimp, DLSS, the C++ runtime)
 *
 * The build profile goes into the pack's manifest: the runtime applies it (BuildProfile.h).
 *
 * It works from the files on disk (not from what the editor has open), so the editor
 * and the command line (Lunex-Editor --compile-project) export the same game.
 */

#include "AssetPack.h"
#include "BuildProfile.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	struct GameExportSettings {
		// Configuration, platform, window, overrides and excluded folders (BuildProfile.h); the fields
		// below that are set win over the profile's
		BuildProfile Profile;
		std::filesystem::path ProjectFile;        // project.lunex
		std::filesystem::path OutputDirectory;    // the game folder (created)
		std::string GameName;                     // name of the exe; empty: the project name
		std::string StartScene;                   // relative to the assets; empty: the project's
		std::string RenderEngine;                 // "Rasterizer" / "PathTracer"; empty: the project's
		std::filesystem::path EngineDirectory;    // holds assets/shaders; empty: found from the working folder
		std::filesystem::path RuntimeDirectory;   // holds Lunex-Runtime.exe; empty: FindRuntimeDirectory()
		bool CompileScripts = true;
	};

	struct GameExportResult {
		bool Success = false;
		std::string Error;
		std::vector<std::string> Warnings;
		std::filesystem::path Executable;
		size_t Files = 0;
		size_t Scripts = 0;
		uint64_t PackBytes = 0;
		float Seconds = 0.0f;
	};

	namespace GameExporter {

		// Next to the editor (same build configuration), or in the engine's bin folder
		std::filesystem::path FindRuntimeDirectory();

		// The folder with the engine's assets/shaders (the editor's working folder)
		std::filesystem::path FindEngineDirectory();

		// A name that can be a file name
		std::string SafeFileName(const std::string& name);

		GameExportResult Export(const GameExportSettings& settings, const AssetPack::Progress& progress = {});

	}

}
