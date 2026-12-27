#pragma once

/**
 * @file PluginManager.h
 * @brief The plugins of the open project (Lunex-ScriptCore/src/LunexPlugin.h).
 *
 * Each folder under Assets/Plugins with a <Name>.luplugin descriptor is a plugin:
 *
 *   Plugin:
 *     Name: Hello
 *     Version: 1.0
 *     Description: "What it does"
 *     Author: "Who made it"
 *     Enabled: true
 *     EditorOnly: false        # true: tools for the editor, left out of games
 *     Module: Hello.cpp        # the file with LUNEX_PLUGIN; every .cpp of the folder is compiled with it
 *
 * When a project opens, its enabled plugins are compiled (when their sources changed, like
 * scripts) and loaded; when it closes, they are unloaded. Games load the DLLs they were exported
 * with. A plugin unloaded while a blueprint uses its nodes leaves them doing nothing.
 */

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Lunex::Plugins {

	struct PluginInfo {
		std::string Name, Version, Description, Author;
		std::filesystem::path Folder, Descriptor, Module;
		bool Enabled = true;
		bool EditorOnly = false;
		bool Loaded = false;
		std::vector<std::string> Errors;   // of the last compile or load
		std::vector<std::string> Services, Commands, Nodes, MenuItems;   // what it added
	};

	struct MenuItem {
		std::string Plugin;
		std::string Path;                  // "Tools/Do It": under the Plugins menu
		std::function<void()> Run;
	};

	struct Command {
		std::string Plugin, Name, Help;
	};

	// The project's plugins: unloads the previous ones, finds, compiles and loads the enabled ones
	void LoadProject(const std::filesystem::path& assetDirectory);
	void UnloadAll();
	// After editing its sources: unload, compile, load again
	bool Reload(const std::string& name);
	// Writes Enabled in the descriptor, and loads or unloads it
	bool SetEnabled(const std::string& name, bool enabled);
	// A new plugin folder from the template (Assets/Plugins/<name>), loaded
	bool Create(const std::string& name, std::string& error);

	const std::vector<PluginInfo>& GetPlugins();
	const std::vector<MenuItem>& GetMenuItems();
	std::vector<Command> GetCommands();
	// A console line ("name args"): false when no plugin has that command
	bool RunCommand(const std::string& line, std::string& output);

	// The editor (menus, OnEditorUpdate) or a game
	void SetEditor(bool editor);
	bool IsEditor();

	// A scene playing (PluginSystem), and the editor's frames
	void SceneStart();
	void SceneUpdate(float deltaTime);
	void SceneStop();
	void EditorUpdate(float deltaTime);

	// Compile Project: the plugins a game takes (enabled, not editor only), compiled now
	bool CompileForGame(const std::filesystem::path& assetDirectory, std::vector<std::filesystem::path>& dlls,
		std::vector<std::filesystem::path>& leftOut, std::string& error);

	// Every plugin of a project compiled (what has changed), loaded or not: with what is wrong in each one
	std::vector<PluginInfo> CompileAll(const std::filesystem::path& assetDirectory);

	// The sources of a plugin folder: the module first
	std::vector<std::filesystem::path> SourcesOf(const PluginInfo& plugin);

}
