#include "stpch.h"
#include "EditorConsoleCommands.h"

#include "Editor/Scene/SceneSession.h"
#include "Editor/Project/ProjectController.h"
#include "Panels/ConsolePanel.h"
#include "Project/ProjectManager.h"
#include "Assets/Core/AssetDatabase.h"
#include "Renderer/Renderer2D.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>

namespace Lunex::EditorConsoleCommands {

	namespace {
		using Args = std::vector<std::string>;

		std::string Lower(std::string text) {
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		void RegisterSceneCommands(ConsolePanel& console, SceneSession& scenes) {
			console.RegisterCommand("load_scene", "Load a scene file", "load_scene <path>", [&console, &scenes](const Args& args) {
				if (args.empty()) { console.AddLog("Usage: load_scene <path>", LogLevel::Warning, "Scene"); return; }
				scenes.Open(args[0]);
				console.AddLog("Scene loaded: " + args[0], LogLevel::Info, "Scene");
			});
			console.RegisterCommand("save_scene", "Save the current scene", "save_scene [path]", [&console, &scenes](const Args& args) {
				if (args.empty()) scenes.Save();
				else scenes.SaveTo(args[0]);
				console.AddLog("Scene saved successfully", LogLevel::Info, "Scene");
			});
			console.RegisterCommand("new_scene", "Create a new empty scene", "new_scene", [&console, &scenes](const Args&) {
				scenes.New();
				console.AddLog("New scene created", LogLevel::Info, "Scene");
			});
			console.RegisterCommand("play", "Start playing the scene", "play", [&console, &scenes](const Args&) {
				scenes.Play();
				console.AddLog("Playing scene...", LogLevel::Info, "Runtime");
			});
			console.RegisterCommand("stop", "Stop playing the scene", "stop", [&console, &scenes](const Args&) {
				scenes.Stop();
				console.AddLog("Scene stopped", LogLevel::Info, "Runtime");
			});
			console.RegisterCommand("list_entities", "List all entities in the scene", "list_entities", [&console, &scenes](const Args&) {
				console.AddLog("Entities in scene:", LogLevel::Info, "Scene");
				int count = 0;
				Scene* scene = scenes.Active().get();
				for (auto id : scene->GetAllEntitiesWith<TagComponent>()) {
					console.AddLog("  - " + Entity{ id, scene }.GetComponent<TagComponent>().Tag, LogLevel::Info, "Scene");
					count++;
				}
				console.AddLog("Total: " + std::to_string(count) + " entities", LogLevel::Info, "Scene");
			});
		}

		void RegisterProjectCommands(ConsolePanel& console, ProjectController& projects, std::function<void()> newProject) {
			console.RegisterCommand("new_project", "Create a new project", "new_project", [&console, newProject](const Args&) {
				if (newProject) newProject();
				console.AddLog("New project created", LogLevel::Info, "Project");
			});
			console.RegisterCommand("save_project", "Save the current project", "save_project", [&projects](const Args&) {
				projects.Save();
			});
		}

		void RegisterAssetCommands(ConsolePanel& console) {
			console.RegisterCommand("refresh_assets", "Refresh the asset database", "refresh_assets", [&console](const Args&) {
				if (!ProjectManager::GetActiveProject()) { console.AddLog("No active project", LogLevel::Warning, "Assets"); return; }
				console.AddLog("Refreshing AssetDatabase...", LogLevel::Info, "Assets");
				ProjectManager::RefreshAssetDatabase();
				const size_t count = ProjectManager::GetAssetDatabase().GetAssetCount();
				console.AddLog("AssetDatabase refreshed: " + std::to_string(count) + " assets", LogLevel::Info, "Assets");
			});
			console.RegisterCommand("list_assets", "List all assets in the database", "list_assets [type]", [&console](const Args& args) {
				if (!ProjectManager::GetActiveProject()) { console.AddLog("No active project", LogLevel::Warning, "Assets"); return; }
				const auto& assets = ProjectManager::GetAssetDatabase().GetAllAssets();
				if (assets.empty()) { console.AddLog("No assets found in database", LogLevel::Info, "Assets"); return; }

				console.AddLog("Assets in database:", LogLevel::Info, "Assets");
				const std::string filter = args.empty() ? std::string() : Lower(args[0]);
				int count = 0;
				for (const auto& [id, entry] : assets) {
					const std::string type = AssetTypeToString(entry.Type);
					if (!filter.empty() && Lower(type).find(filter) == std::string::npos) continue;
					console.AddLog("  [" + type + "] " + entry.Name, LogLevel::Info, "Assets");
					count++;
				}
				console.AddLog("Total: " + std::to_string(count) + " assets", LogLevel::Info, "Assets");
			});
		}

		void RegisterStatsCommands(ConsolePanel& console) {
			console.RegisterCommand("fps", "Show current FPS", "fps", [&console](const Args&) {
				const auto stats = Renderer2D::GetStats();
				console.AddLog("FPS: " + std::to_string(1.0f / ImGui::GetIO().DeltaTime), LogLevel::Info, "Performance");
				console.AddLog("Draw Calls: " + std::to_string(stats.DrawCalls), LogLevel::Info, "Performance");
			});
		}
	}

	void Register(ConsolePanel& console, SceneSession& scenes, ProjectController& projects, std::function<void()> newProject) {
		RegisterSceneCommands(console, scenes);
		RegisterProjectCommands(console, projects, std::move(newProject));
		RegisterStatsCommands(console);
		RegisterAssetCommands(console);
	}

}
