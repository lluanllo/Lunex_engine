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
 * The build profile comes in the pack (BuildProfile.h). Shipping games ignore the options marked
 * (dev): they are for testing the game, not for players.
 *
 *   --pack <file.lnxpak>        another pack than the one named like the exe
 *   --project <project.lunex>   run a project from its folder, without a pack (the
 *                               working folder must hold the engine assets)
 *   --profile <name>            with --project: one of its build profiles (BuildProfiles.yaml)
 *   --scene <scene>             (dev) start in another scene (relative to the assets)
 *   --pathtracer / --rasterizer (dev) the engine that draws, instead of the project's
 *   --fullscreen / --windowed   start in full screen or in a window (F11 switches)
 *   --default-options           without the options the player saved (GameOptions.h): when a saved
 *                               resolution does not work on this screen
 *   --opengl / --vulkan         the graphics API, instead of the profile's
 *   --frame-generation / --no-frame-generation   DLSS Frame Generation, instead of the project's
 *   --debug-draw                (dev) shows what scripts and blueprints draw to debug
 *   --exec "<command>; <command>"  (dev) console commands once the game started
 *   --console / --stats         (dev) the console (F1 or `) or the stats (F3) open at start
 *   --host [port]               multiplayer: this game is the server (port 7777 by default)
 *   --join <address[:port]>     multiplayer: joins a server
 *   --player <name>             the name of this player
 *   --bind <address>            a server: listen only on this address (127.0.0.1: this machine)
 *   --max-players <n>           a server: how many players fit (the host included; 8 by default)
 *   --net-lag <ms> --net-jitter <ms> --net-loss <percent>   (dev) a worse network than the real one
 *   --quit-on-disconnect        a client that leaves or loses the server closes
 *   --session <name>            a server: the name players see when they look for games
 *   --master <address[:port]>   the master server (Lunex-MasterServer): servers are listed there,
 *                               searches ask it (port 7790 by default)
 *   --private                   a server: not found by searches (only --join with its address)
 *   --discovery-port <port>     the port LAN searches use (7778 by default)
 *   --join-first [seconds]      looks for games (the LAN and the master) and joins the first one
 *   --frames <n> --screenshot <file.png>   automated runs: a picture of the window
 *                               after n frames, then quit
 */

#include "Core/Application.h"
#include "Project/Export/BuildProfile.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace Lunex {

	struct GameBoot {
		std::shared_ptr<void> InUse;   // the unpacked folder: another build is not put over it while this one runs
		std::string Title = "Lunex Game";
		std::filesystem::path ProjectFile;
		bool FromSource = false;          // --project: a project folder, not a compiled game (scripts compile when stale)
		std::string StartScene;           // empty: the project's
		std::string RenderEngine;         // empty: the project's
		bool Fullscreen = false;
		bool ForceWindowMode = false;     // --fullscreen / --windowed: over the player's saved option
		bool ForceRenderEngine = false;   // --pathtracer / --rasterizer: the same
		bool DefaultOptions = false;      // --default-options
		bool DebugDraw = false;           // the lines and texts of scripts (draw) and blueprints
		uint32_t QuitAfterFrames = 0;     // 0: runs until the game quits
		std::filesystem::path Screenshot;
		int FrameGeneration = 0;          // the project's PostProcessPreferences.FrameGeneration (0 off, 1 on, 2 the game turns it on)
		BuildProfile Profile;             // of the pack; with --project, --profile or a Development one
		std::string Exec;                 // console commands at start (Development)
		bool ShowConsole = false, ShowStats = false;   // (Development)
		bool ForceOpenGL = false, ForceVulkan = false;
		// Multiplayer from the command line
		bool NetHost = false;
		std::string NetJoin;              // address
		uint16_t NetPort = 7777;
		std::string PlayerName;
		float NetLag = 0.0f, NetJitter = 0.0f, NetLoss = 0.0f;   // (Development)
		bool QuitOnDisconnect = false;
		std::string BindAddress;
		uint32_t MaxPlayers = 0;          // 0: the session's default
		std::string SessionName, MasterServer;
		bool Private = false;
		uint16_t DiscoveryPort = 0;       // 0: the default
		float JoinFirst = 0.0f;           // seconds of search; 0: no

		bool DevTools() const { return !Profile.IsShipping(); }

		// Finds and unpacks the game; changes the working folder to the engine assets
		static bool Prepare(const ApplicationCommandLineArgs& args, GameBoot& boot, std::string& error);

		// The arguments for Application: the profile's graphics API unless --opengl or --vulkan was asked for
		static ApplicationCommandLineArgs GraphicsArgs(const ApplicationCommandLineArgs& args, const GameBoot& boot);

		static void ShowError(const std::string& message);

	private:
		static bool PrepareGame(const ApplicationCommandLineArgs& args, GameBoot& boot, std::string& error);
	};

}
