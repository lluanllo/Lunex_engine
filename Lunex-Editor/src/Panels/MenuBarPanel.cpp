/**
 * @file MenuBarPanel.cpp
 * @brief Menu Bar Panel - Main application menu bar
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

#include "stpch.h"
#include "MenuBarPanel.h"
#include "Plugins/PluginManager.h"
#include "RHI/RHI.h"

// Lunex UI Framework
#include "../UI/UICore.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"
#include "../UI/Lunexi/Theme.h"

#include <imgui.h>

namespace Lunex {

	// ============================================================================
	// MENU BAR STYLE CONSTANTS
	// ============================================================================
	
	namespace MenuBarStyle {
		constexpr float LogoPadding = 4.0f;
		constexpr float LogoSpacing = 10.0f;
		constexpr float FramePaddingX = 20.0f;
		constexpr float FramePaddingY = 20.0f;
		
		inline UI::Color SceneNameColor()   { return UI::Color(0.80f, 0.80f, 0.80f, 1.0f); }
		inline UI::Color ProjectNameColor() { return UI::Color(0.60f, 0.60f, 0.60f, 1.0f); }
	}

	// ============================================================================
	// MAIN RENDER
	// ============================================================================

	void MenuBarPanel::OnImGuiRender() {
		using namespace UI;
		
		ScopedColor popupColors({
			{ImGuiCol_PopupBg, Color(0.171f, 0.171f, 0.171f, 1.0f)},
			{ImGuiCol_Border, Color(0.08f, 0.08f, 0.09f, 1.0f)},
			{ImGuiCol_Header, Color(0.231f, 0.231f, 0.231f, 1.0f)},
			{ImGuiCol_HeaderHovered, Color(0.26f, 0.50f, 0.85f, 0.55f)},
			{ImGuiCol_HeaderActive, Color(0.26f, 0.50f, 0.85f, 0.75f)},
			{ImGuiCol_Text, Color(0.92f, 0.92f, 0.94f, 1.0f)},
			{ImGuiCol_Separator, Color(0.08f, 0.08f, 0.09f, 1.0f)}
		});
		ScopedStyle popupPadding(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
		ScopedStyle popupRounding(ImGuiStyleVar_PopupRounding, 6.0f);
		ScopedStyle popupItemSpacing(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));
		ScopedStyle popupFramePadding(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 4.0f));
		
		// Increase menu bar height
		ScopedStyle menuBarFramePadding(ImGuiStyleVar_FramePadding, ImVec2(MenuBarStyle::FramePaddingX, MenuBarStyle::FramePaddingY));

		if (BeginMenuBar()) {
			// Logo
			RenderLogo();
			
			// File Menu
			RenderFileMenu();
			
			// Edit Menu
			RenderEditMenu();
			
			// View Menu
			RenderViewMenu();
			
			// Build Menu (Build Profiles: compile the project into a game)
			RenderBuildMenu();

			// Plugins Menu (the project's plugins, and what they add)
			RenderPluginsMenu();

			// Preferences Menu
			RenderPreferencesMenu();
			
			// Help Menu
			RenderHelpMenu();
			
			// Scene & Project names (right side)
			RenderStatusInfo();

			EndMenuBar();
		}
	}

	// ============================================================================
	// LOGO
	// ============================================================================

	void MenuBarPanel::RenderLogo() {
		if (!m_LogoTexture) {
			m_LogoTexture = Texture2D::Create("Resources/Icons/LunexLogo/LunexLogo.png");
		}

		if (m_LogoTexture && m_LogoTexture->IsLoaded()) {
			using namespace UI;
			
			float menuBarHeight = ImGui::GetFrameHeight();
			float logoSize = menuBarHeight - MenuBarStyle::LogoPadding;

			// Center vertically
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);

			Image(m_LogoTexture, Size(logoSize, logoSize), true);
			
			SameLine();
			Dummy(Size(MenuBarStyle::LogoSpacing, 0.0f));
			SameLine();
		}
	}

	// ============================================================================
	// FILE MENU
	// ============================================================================

	void MenuBarPanel::RenderBuildMenu() {
		using namespace UI;
		if (BeginMenu("Build")) {
			if (MenuItem("Build Profiles...", "Ctrl+Shift+B") && OnCompileProject) OnCompileProject();
			EndMenu();
		}
	}

	void MenuBarPanel::RenderPluginsMenu() {
		using namespace UI;
		if (!BeginMenu("Plugins")) return;
		if (MenuItem("Plugin Manager...") && OnOpenPlugins) OnOpenPlugins();
		const auto& items = Plugins::GetMenuItems();
		if (!items.empty()) ImGui::Separator();
		// "A/B/C": submenus A and B, item C
		std::function<void()> run;
		for (const Plugins::MenuItem& item : items) {
			std::vector<std::string> parts;
			size_t start = 0;
			for (size_t slash; (slash = item.Path.find('/', start)) != std::string::npos; start = slash + 1) parts.push_back(item.Path.substr(start, slash - start));
			parts.push_back(item.Path.substr(start));
			size_t opened = 0;
			while (opened + 1 < parts.size() && ImGui::BeginMenu(parts[opened].c_str())) ++opened;
			if (opened + 1 == parts.size() && ImGui::MenuItem(parts.back().c_str())) run = item.Run;
			for (size_t i = 0; i < opened; ++i) ImGui::EndMenu();
		}
		EndMenu();
		if (run) run();   // (after the menu: it may change the list)
	}

	void MenuBarPanel::RenderFileMenu() {
		using namespace UI;
		
		if (BeginMenu("File")) {
			// Project section
			SeparatorText("Project");

			if (MenuItem("New Project", "Ctrl+Shift+N")) {
				if (m_OnNewProject) m_OnNewProject();
			}

			if (MenuItem("Open Project...", "Ctrl+Shift+O")) {
				if (m_OnOpenProject) m_OnOpenProject();
			}

			if (MenuItem("Save Project", "Ctrl+Shift+S")) {
				if (m_OnSaveProject) m_OnSaveProject();
			}

			if (MenuItem("Save Project As...")) {
				if (m_OnSaveProjectAs) m_OnSaveProjectAs();
			}

			if (MenuItem("Version Control...") && OnOpenVersionControl) OnOpenVersionControl();

			Separator();

			// Scene section
			SeparatorText("Scene");

			if (MenuItem("New Scene", "Ctrl+N")) {
				if (m_OnNewScene) m_OnNewScene();
			}

			if (MenuItem("Open Scene...", "Ctrl+O")) {
				if (m_OnOpenScene) m_OnOpenScene();
			}

			if (MenuItem("Save Scene", "Ctrl+S")) {
				if (m_OnSaveScene) m_OnSaveScene();
			}

			if (MenuItem("Save Scene As...", "Ctrl+Alt+S")) {
				if (m_OnSaveSceneAs) m_OnSaveSceneAs();
			}

			Separator();

			if (MenuItem("Exit")) {
				if (m_OnExit) m_OnExit();
			}

			EndMenu();
		}
	}

	// ============================================================================
	// EDIT MENU
	// ============================================================================

	void MenuBarPanel::RenderEditMenu() {
		using namespace UI;
		
		if (BeginMenu("Edit")) {
			if (MenuItem("Undo", "Ctrl+Z", false, CanUndo && CanUndo()) && OnUndo) OnUndo();
			if (MenuItem("Redo", "Ctrl+Y", false, CanRedo && CanRedo()) && OnRedo) OnRedo();
			if (MenuItem("History") && OnOpenHistory) OnOpenHistory();
			Separator();
			if (MenuItem("Cut", "Ctrl+X", false, CanCopy && CanCopy()) && OnCut) OnCut();
			if (MenuItem("Copy", "Ctrl+C", false, CanCopy && CanCopy()) && OnCopy) OnCopy();
			if (MenuItem("Paste", "Ctrl+V", false, CanPaste && CanPaste()) && OnPaste) OnPaste();
			EndMenu();
		}
	}

	// ============================================================================
	// VIEW MENU
	// ============================================================================

	void MenuBarPanel::RenderViewMenu() {
		using namespace UI;
		
		if (BeginMenu("View")) {
			// Always there: the entry brings its tab to the front
			for (const char* panel : { "Viewport", "Scene Hierarchy", "Properties", "Content Browser", "Settings" })
				if (MenuItem(panel)) ImGui::SetWindowFocus(panel);
			Separator();
			if (MenuItem("Console", "`", IsConsoleOpen && IsConsoleOpen()) && OnToggleConsole) OnToggleConsole();
			if (MenuItem("Stats", "F1", IsStatsOpen && IsStatsOpen()) && OnToggleStats) OnToggleStats();
			if (MenuItem("Scene Cost", nullptr, IsSceneCostOpen && IsSceneCostOpen()) && OnToggleSceneCost) OnToggleSceneCost();
			if (MenuItem("Timeline", nullptr, IsTimelineOpen && IsTimelineOpen()) && OnToggleTimeline) OnToggleTimeline();
			Separator();
			if (MenuItem("UI Editor") && OnOpenUIEditor) OnOpenUIEditor();
			if (MenuItem("Sequencer (cinematics)") && OnOpenSequencer) OnOpenSequencer();
			if (MenuItem("Animation Editor") && m_OnOpenAnimationEditor) m_OnOpenAnimationEditor();
			if (MenuItem("Audio (mixer, events, Wwise)") && OnOpenAudio) OnOpenAudio();
			EndMenu();
		}
	}

	// ============================================================================
	// PREFERENCES MENU
	// ============================================================================

	void MenuBarPanel::RenderPreferencesMenu() {
		using namespace UI;
		
		if (BeginMenu("Preferences")) {
			if (MenuItem("Input Settings", "Ctrl+K")) {
				if (m_OnOpenInputSettings) m_OnOpenInputSettings();
			}
			
			if (MenuItem("Outline & Colliders")) {
				if (m_OnOpenOutlinePreferences) m_OnOpenOutlinePreferences();
			}
			
			if (MenuItem("JobSystem Monitor")) {
				if (m_OnOpenJobSystemPanel) m_OnOpenJobSystemPanel();
			}

			Separator();
			if (BeginMenu("Theme")) {
				for (const auto& theme : UI::Theme::GetPresets()) {
					if (MenuItem(theme.Name.c_str(), nullptr, theme.Name == UI::Theme::GetCurrent().Name))
						UI::Theme::SetCurrent(theme.Name);
				}
				EndMenu();
			}
EndMenu();
		}
	}

	// ============================================================================
	// HELP MENU
	// ============================================================================

	void MenuBarPanel::RenderHelpMenu() {
		using namespace UI;
		
		if (BeginMenu("Help")) {
			if (MenuItem("Keyboard Shortcuts", "Ctrl+K") && m_OnOpenInputSettings) m_OnOpenInputSettings();
			Separator();
			// What a report of a problem needs
			const std::string graphics = std::string(RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan ? "Vulkan" : "OpenGL") + ", " +
				(RHI::RHIDevice::Get() ? RHI::RHIDevice::Get()->GetDeviceName() : std::string("no device"));
			ImGui::TextDisabled("Lunex Editor, built %s", __DATE__);
			ImGui::TextDisabled("%s", graphics.c_str());
			if (MenuItem("Copy This")) ImGui::SetClipboardText(("Lunex Editor, built " __DATE__ ", " + graphics).c_str());
			EndMenu();
		}
	}

	// ============================================================================
	// STATUS INFO (Scene & Project names)
	// ============================================================================

	void MenuBarPanel::RenderStatusInfo() {
		using namespace UI;
		
		float availWidth = ImGui::GetContentRegionAvail().x;

		float sceneTextWidth = ImGui::CalcTextSize(m_SceneName.c_str()).x;
		float versionTextWidth = ImGui::CalcTextSize(m_ProjectName.c_str()).x;

		float centerPos = (availWidth - sceneTextWidth) * 0.5f;

		if (centerPos > 10.0f && centerPos + sceneTextWidth < availWidth - versionTextWidth - 20.0f) {
			// Scene name (centered)
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + centerPos);
			
			{
				ScopedColor sceneColor(ImGuiCol_Text, MenuBarStyle::SceneNameColor());
				Text("%s", m_SceneName.c_str());
			}

			// Project name (right-aligned)
			SameLine();
			float rightPos = availWidth - versionTextWidth - 10.0f;
			if (rightPos > ImGui::GetCursorPosX()) {
				ImGui::SetCursorPosX(ImGui::GetCursorPosX() + rightPos - ImGui::GetCursorPosX());
				
				ScopedColor projectColor(ImGuiCol_Text, MenuBarStyle::ProjectNameColor());
				Text("%s", m_ProjectName.c_str());
			}
		}
	}

} // namespace Lunex