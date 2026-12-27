#pragma once

/**
 * @file BuildProfile.h
 * @brief How a project is compiled into a game: build profiles (BuildProfiles.yaml next to
 * project.lunex) and what a running game knows about the build it came from.
 *
 * A profile picks the configuration, the platform, the graphics API, the window, and
 * the settings it changes for that target:
 *   Development  the game has its developer tools: console (F1 or `), stats (F3), the
 *                command line options for testing (--scene, --exec, --debug-draw...)
 *   Shipping     what players get: no developer tools, those options are ignored, the
 *                log only keeps warnings and errors
 * Overrides are project settings by path ("PostProcessPreferences.EnableSSGI = false"),
 * applied when the game starts; a "Low" profile turns off the expensive effects.
 * Excluded folders (relative to the assets) stay out of the pack: tests, work in progress.
 *
 * The exporter writes the profile into the game manifest; the runtime reads it back.
 * Scripts and blueprints read "Build.Configuration" ("Editor", "Development", "Shipping"),
 * "Build.Profile", "Build.Platform" and "Build.IsShipping" (Lunex.Settings).
 */

#include "Project/Settings/SettingsAccess.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace YAML { class Emitter; class Node; }

namespace Lunex {

	enum class BuildConfiguration { Development = 0, Shipping = 1 };

	const char* BuildConfigurationName(BuildConfiguration configuration);
	// "Development" / "Shipping" (any case; "Dev", "Ship" too)
	bool BuildConfigurationFromName(const std::string& name, BuildConfiguration& out);

	struct BuildSettingOverride {
		std::string Path;     // "Section.Field" or "Section.Group.Field"
		std::string Value;    // "false", "0.5", "1 2 3", "Rasterizer"
	};

	struct BuildProfile {
		std::string Name = "Development";
#ifdef _WIN32
		std::string Platform = "Windows";       // the system the game is built for: the one the editor runs on
#else
		std::string Platform = "Linux";
#endif
		BuildConfiguration Configuration = BuildConfiguration::Development;
		std::string GraphicsApi = "Vulkan";     // "Vulkan" or "OpenGL"
		std::string RenderEngine;               // empty: the project's
		std::string StartScene;                 // relative to the assets; empty: the project's
		std::string GameName;                   // empty: the project's name
		std::string OutputDirectory;            // empty: next to the project folder (DefaultOutput)
		bool Fullscreen = false;
		uint32_t Width = 0, Height = 0;         // window; 0: the project's resolution
		int VSync = -1;                         // -1: the project's, 0 off, 1 on
		int FrameRateLimit = 0;                 // frames per second, 0: no limit
		bool IncludeCache = true;               // the textures and models already prepared: a bigger game, a much shorter first start
		bool KeepImages = false;                // also the images whose prepared texture goes (with IncludeCache): only for scripts that read the files
		std::vector<BuildSettingOverride> Overrides;
		std::vector<std::string> ExcludeFolders;   // relative to the assets

		bool IsShipping() const { return Configuration == BuildConfiguration::Shipping; }

		void Save(YAML::Emitter& out) const;
		// Fields the node lacks keep their value
		void Load(const YAML::Node& node);
	};

	namespace BuildProfiles {

		struct List {
			std::vector<BuildProfile> Profiles;
			std::string Selected;   // the one the Build Profiles window shows

			BuildProfile* Find(const std::string& name);
			const BuildProfile* Find(const std::string& name) const;
		};

		// <project folder>/BuildProfiles.yaml
		std::filesystem::path FileFor(const std::filesystem::path& projectFile);
		// The project's profiles; Development and Shipping when it has no file (or a damaged one)
		List Load(const std::filesystem::path& projectFile);
		bool Save(const std::filesystem::path& projectFile, const List& list);
		List Defaults();

		// <folder above the project>/<Game>-<Profile>: outside the project, so it never packs itself
		std::filesystem::path DefaultOutput(const std::filesystem::path& projectFile, const std::string& game, const std::string& profile);

		// "true", "off", "0.5", "1, 2, 3": numbers (bools 0 / 1); anything else: text
		SettingValue ParseValue(const std::string& text);
		// The overrides of a profile on the loaded project's settings; the paths that failed go to `failed`
		int ApplyOverrides(const std::vector<BuildSettingOverride>& overrides, std::vector<std::string>* failed = nullptr);

	}

	// The build the running program is: the editor, or a compiled game and its profile
	namespace GameBuild {

		void SetGame(const BuildProfile& profile);
		bool IsGame();
		bool IsShipping();
		// "Editor", "Development" or "Shipping"
		std::string ConfigurationName();
		const BuildProfile& Profile();

	}

}
