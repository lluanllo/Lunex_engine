/**
 * @file MenuBarPanel.h
 * @brief Menu Bar Panel - Main application menu
 * 
 * Features:
 * - File menu (Project & Scene operations)
 * - Edit menu (Undo/Redo, Clipboard)
 * - View menu (Panel visibility)
 * - Preferences menu (Settings)
 * - Help menu
 * - Logo display
 * - Project/Scene name display
 */

#pragma once

#include "Renderer/Texture.h"
#include "Core/Core.h"

#include "UI/Icons/Icons.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Lunex {

	// A line of a menu: the menus draw them, and the search box finds them
	struct MenuEntry {
		std::string Section, Name;
		UI::Icon Symbol = UI::Icon::File;
		std::function<void()> Run;
		std::string Help = {};
		std::string Shortcut = {};
		bool Enabled = true;
		std::optional<bool> Checked = {};
	};

	class MenuBarPanel {
	public:
		MenuBarPanel() = default;

		// (menu, its lines), as they are now
		static constexpr const char* Menus[] = { "File", "Edit", "View", "Build", "Preferences", "Help" };
		std::vector<MenuEntry> GetEntries(const std::string& menu) const;
		std::function<void()> OnSearch;                                     // the box that finds everything
		// The projects opened last, and how to open one
		std::function<std::vector<std::filesystem::path>()> GetRecentProjects;
		std::function<void(const std::filesystem::path&)> OnOpenRecentProject;
		
		void OnImGuiRender();
		
		// Project callbacks
		void SetOnNewProjectCallback(const std::function<void()>& callback) { m_OnNewProject = callback; }
		void SetOnOpenProjectCallback(const std::function<void()>& callback) { m_OnOpenProject = callback; }
		void SetOnSaveProjectCallback(const std::function<void()>& callback) { m_OnSaveProject = callback; }
		void SetOnSaveProjectAsCallback(const std::function<void()>& callback) { m_OnSaveProjectAs = callback; }
		
		// Scene callbacks
		void SetOnNewSceneCallback(const std::function<void()>& callback) { m_OnNewScene = callback; }
		void SetOnOpenSceneCallback(const std::function<void()>& callback) { m_OnOpenScene = callback; }
		void SetOnSaveSceneCallback(const std::function<void()>& callback) { m_OnSaveScene = callback; }
		void SetOnSaveSceneAsCallback(const std::function<void()>& callback) { m_OnSaveSceneAs = callback; }
		
		// Other callbacks
		void SetOnExitCallback(const std::function<void()>& callback) { m_OnExit = callback; }
		std::function<void()> OnUndo, OnRedo, OnOpenHistory, OnOpenAudio, OnOpenVersionControl, OnOpenMultiplayer, OnTakePicture, OnSaveAll;
		std::function<void()> OnOpenUIEditor, OnOpenSequencer;
		std::function<void()> OnCompileProject;   // Build > Compile Project
		std::function<void()> OnOpenPlugins;      // Plugins > Plugin Manager
		std::function<bool()> CanUndo, CanRedo;
		void SetOnOpenInputSettingsCallback(const std::function<void()>& callback) { m_OnOpenInputSettings = callback; }
		void SetOnOpenJobSystemPanelCallback(const std::function<void()>& callback) { m_OnOpenJobSystemPanel = callback; }
		void SetOnOpenAnimationEditorCallback(const std::function<void()>& callback) { m_OnOpenAnimationEditor = callback; }
void SetOnOpenOutlinePreferencesCallback(const std::function<void()>& callback) { m_OnOpenOutlinePreferences = callback; }
		
		// Display info
		void SetProjectName(const std::string& name) { m_ProjectName = name; }
		// Edit: the entity clipboard
		std::function<void()> OnCut, OnCopy, OnPaste;
		std::function<bool()> CanCopy, CanPaste;
		// View
		std::function<void()> OnToggleTimeline, OnToggleStats, OnToggleConsole, OnToggleSceneCost;
		std::function<bool()> IsTimelineOpen, IsStatsOpen, IsConsoleOpen, IsSceneCostOpen;

		void SetSceneName(const std::string& name) { m_SceneName = name; }
		
	private:
		// Render helpers
		void RenderLogo();
		void RenderMenu(const char* menu);
		void RenderLayouts();
		void RenderPluginsMenu();
		void RenderStatusInfo();

	private:
		char m_LayoutName[64] = {};       // being typed in View > Layout
		std::string m_LayoutError;
		// Project callbacks
		std::function<void()> m_OnNewProject;
		std::function<void()> m_OnOpenProject;
		std::function<void()> m_OnSaveProject;
		std::function<void()> m_OnSaveProjectAs;
		
		// Scene callbacks
		std::function<void()> m_OnNewScene;
		std::function<void()> m_OnOpenScene;
		std::function<void()> m_OnSaveScene;
		std::function<void()> m_OnSaveSceneAs;
		
		// Other callbacks
		std::function<void()> m_OnExit;
		std::function<void()> m_OnOpenInputSettings;
		std::function<void()> m_OnOpenJobSystemPanel;
		std::function<void()> m_OnOpenAnimationEditor;
std::function<void()> m_OnOpenOutlinePreferences;
		
		// Display info
		std::string m_ProjectName = "No Project";
		std::string m_SceneName = "Untitled";
		Ref<Texture2D> m_LogoTexture;
	};

} // namespace Lunex
