#include "stpch.h"
#include "EditorConsoleCommands.h"

#include "Editor/Scene/SceneSession.h"
#include "Editor/Project/ProjectController.h"
#include "Panels/ConsolePanel.h"
#include "Plugins/PluginManager.h"
#include "Plugins/PluginPackage.h"
#include "Project/ProjectManager.h"
#include "Assets/Core/AssetDatabase.h"
#include "Renderer/Renderer2D.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Serialization/SerializationCheck.h"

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
				scenes.RequestOpen(args[0]);
			});
			console.RegisterCommand("save_scene", "Save the current scene", "save_scene [path]", [&console, &scenes](const Args& args) {
				// A scene without a file asks for one: the answer comes later
				auto tell = [&console](bool saved) { if (saved) console.AddLog("Scene saved successfully", LogLevel::Info, "Scene"); };
				if (args.empty()) scenes.Save(tell);
				else tell(scenes.SaveTo(args[0]));
			});
			console.RegisterCommand("new_scene", "Create a new empty scene", "new_scene", [&console, &scenes](const Args&) {
				scenes.RequestNew();
			});
			console.RegisterCommand("play", "Start playing the scene", "play", [&console, &scenes](const Args&) {
				scenes.Play();
				console.AddLog("Playing scene...", LogLevel::Info, "Runtime");
			});
			console.RegisterCommand("stop", "Stop playing the scene", "stop", [&console, &scenes](const Args&) {
				scenes.Stop();
				console.AddLog("Scene stopped", LogLevel::Info, "Runtime");
			});
			console.RegisterCommand("check_saving", "Look for values that scene files lose: of every component, and of the entities of this scene", "check_saving", [&console, &scenes](const Args&) {
				auto tell = [&console](const char* what, const SerializationCheck::Report& report) {
					for (const std::string& finding : report.Findings) console.AddLog(finding, LogLevel::Warning, "Scene");
					const std::string text = std::to_string(report.Checked) + " " + what + " checked, " + std::to_string(report.Findings.size()) + " do not come back as they were";
					console.AddLog(text, LogLevel::Info, "Scene");
					LNX_LOG_INFO("check_saving: {0}", text);
					for (const std::string& finding : report.Findings) LNX_LOG_TRACE("check_saving: {0}", finding);
				};
				tell("component values", SerializationCheck::Components());
				tell("entities", SerializationCheck::Entities(scenes.Active()));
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
			console.RegisterCommand("export_plugin", "Pack a plugin of the project in one file, to import it in another one", "export_plugin <name> <file.lxplugin>", [&console](const Args& args) {
				if (args.size() != 2) { console.AddLog("Usage: export_plugin <name> <file.lxplugin>", LogLevel::Warning, "Project"); return; }
				for (const Plugins::PluginInfo& plugin : Plugins::GetPlugins()) {
					if (plugin.Name != args[0]) continue;
					std::string error;
					if (Plugins::ExportPackage(plugin.Folder, args[1], error)) console.AddLog(plugin.Name + " exported to " + args[1], LogLevel::Info, "Project");
					else console.AddLog(error, LogLevel::Error, "Project");
					return;
				}
				console.AddLog("No plugin is called " + args[0], LogLevel::Warning, "Project");
			});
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
