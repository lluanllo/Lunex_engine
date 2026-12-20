#pragma once

/**
 * @file GameBoot.h
 * @brief What the runtime does before the window opens: find the game and unpack it.
 *
 * A compiled game is <Game>.exe next to <Game>.lnxpak. The pack is unpacked once per
 * build to %LOCALAPPDATA%/Lunex/Games/<Game>, and the runtime works from there (the
 * engine reads its shaders and fonts relative to the working folder).
 *
 * Command line:
 *   --pack <file.lnxpak>        another pack than the one named like the exe
 *   --project <project.lunex>   run a project from its folder, without a pack (the
 *                               working folder must hold the engine assets)
 *   --scene <scene>             start in another scene (relative to the assets)
 *   --pathtracer / --rasterizer the engine that draws, instead of the project's
 *   --fullscreen                start in full screen (F11 switches)
 *   --opengl                    OpenGL instead of Vulkan
 *   --frame-generation / --no-frame-generation   DLSS Frame Generation, instead of the project's
 *   --debug-draw                           shows what scripts and blueprints draw to debug
 *   --frames <n> --screenshot <file.png>   automated runs: a picture of the window
 *                               after n frames, then quit
 */

#include "Core/Application.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace Lunex {

	struct GameBoot {
		std::string Title = "Lunex Game";
		std::filesystem::path ProjectFile;
		std::string StartScene;           // empty: the project's
		std::string RenderEngine;         // empty: the project's
		bool Fullscreen = false;
		bool DebugDraw = false;           // the lines and texts of scripts (draw) and blueprints
		uint32_t QuitAfterFrames = 0;     // 0: runs until the game quits
		std::filesystem::path Screenshot;
		int FrameGeneration = 0;          // the project's PostProcessPreferences.FrameGeneration (0 off, 1 on, 2 the game turns it on)

		// Finds and unpacks the game; changes the working folder to the engine assets
		static bool Prepare(const ApplicationCommandLineArgs& args, GameBoot& boot, std::string& error);

		// The arguments for Application: Vulkan unless --opengl was asked for
		static ApplicationCommandLineArgs GraphicsArgs(const ApplicationCommandLineArgs& args);

		static void ShowError(const std::string& message);

	private:
		static bool PrepareGame(const ApplicationCommandLineArgs& args, GameBoot& boot, std::string& error);
	};

}
