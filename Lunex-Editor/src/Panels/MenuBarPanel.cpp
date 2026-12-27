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
 * - The box that searches everything
 * - Project/Scene name display
 */

#include "stpch.h"
#include "MenuBarPanel.h"
#include "Editor/Layout/EditorLayouts.h"

#include "Editor/Code/VisualStudio.h"
#include "Plugins/PluginManager.h"
#include "RHI/RHI.h"

// Lunex UI Framework
#include "../UI/UICore.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"
#include "../UI/Lunexi/Theme.h"
#include "UI/Controls/ContextMenu.h"
#include "Input/InputManager.h"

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
			{ImGuiCol_PopupBg, Colors::BgLight()},
			{ImGuiCol_Border, Colors::BorderLight()},
			{ImGuiCol_Header, Colors::Primary().WithAlpha(0.35f)},
			{ImGuiCol_HeaderHovered, Colors::Primary().WithAlpha(0.30f)},
			{ImGuiCol_HeaderActive, Colors::Primary().WithAlpha(0.45f)},
			{ImGuiCol_Text, Colors::TextPrimary()},
			{ImGuiCol_Separator, Colors::BorderLight()}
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
			
			for (const char* menu : Menus) {
				RenderMenu(menu);
				if (std::string_view(menu) == "Build") RenderPluginsMenu();   // (the project's plugins, and what they add)
			}
			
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
	// MENUS
	// ============================================================================

	namespace {
		// The keys an action has now: they can be changed in the input settings
		std::string KeysOf(const char* action) {
			const auto bindings = InputManager::Get().GetKeyMap().GetBindingsFor(action);
			return bindings.empty() ? std::string() : bindings.front().ToString();
		}

		std::string GraphicsText() {
			return std::string(RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan ? "Vulkan" : "OpenGL") + ", " +
				(RHI::RHIDevice::Get() ? RHI::RHIDevice::Get()->GetDeviceName() : std::string("no device"));
		}
	}

	std::vector<MenuEntry> MenuBarPanel::GetEntries(const std::string& menu) const {
		using UI::Icon;
		const auto is = [](const std::function<bool()>& ask) { return ask && ask(); };
		if (menu == "File") return {
			{ "Scene", "New Scene", Icon::Plus, m_OnNewScene, "Start an empty scene", KeysOf("Editor.NewScene") },
			{ "Scene", "Open Scene...", Icon::AssetScene, m_OnOpenScene, "Choose a scene of the project", KeysOf("Editor.OpenScene") },
			{ "Scene", "Save Scene", Icon::Save, m_OnSaveScene, "Write the scene to its file", KeysOf("Editor.SaveScene") },
			{ "Scene", "Save Scene As...", Icon::Duplicate, m_OnSaveSceneAs, "Write the scene to another file", KeysOf("Editor.SaveSceneAs") },
			{ "Scene", "Save All", Icon::Save, OnSaveAll, "The scene, everything open in an asset editor and the settings of the project", KeysOf("Editor.SaveAll") },
			{ "Project", "New Project...", Icon::Plus, m_OnNewProject, "Create a game or a plugin", KeysOf("Editor.NewProject") },
			{ "Project", "Open Project...", Icon::FolderOpen, m_OnOpenProject, "Open the project of another folder", KeysOf("Editor.OpenProject") },
			{ "Project", "Save Project", Icon::Save, m_OnSaveProject, "Write the settings of the project", KeysOf("Editor.SaveProject") },
			{ "Project", "Save Project As...", Icon::Duplicate, m_OnSaveProjectAs, "Copy the project, with its assets, to another folder and go on in the copy" },
			{ "Project", "Version Control...", Icon::Branch, OnOpenVersionControl, "Commits, branches and what has changed, with git" },
			{ "", "Exit", Icon::Exit, m_OnExit, "Close the editor" },
		};
		if (menu == "Edit") return {
			{ "", "Undo", Icon::Undo, OnUndo, "Take back the last change", KeysOf("Edit.Undo"), is(CanUndo) },
			{ "", "Redo", Icon::Redo, OnRedo, "Make again what was taken back", KeysOf("Edit.Redo"), is(CanRedo) },
			{ "", "History", Icon::History, OnOpenHistory, "Every change, to go back to any of them" },
			{ "Entities", "Cut", Icon::Cut, OnCut, "Take the selected entities to the clipboard", KeysOf("Editor.CutEntities"), is(CanCopy) },
			{ "Entities", "Copy", Icon::Duplicate, OnCopy, "Copy the selected entities", KeysOf("Editor.CopyEntities"), is(CanCopy) },
			{ "Entities", "Paste", Icon::Paste, OnPaste, "Put the entities of the clipboard in the scene", KeysOf("Editor.PasteEntities"), is(CanPaste) },
		};
		if (menu == "View") {
			// Always there: the entry brings its tab to the front
			const auto front = [](const char* panel) { return [panel] { ImGui::SetWindowFocus(panel); }; };
			return {
				{ "Panels", "Viewport", Icon::EntityCamera, front("Viewport"), "Bring the view of the scene to the front" },
				{ "Panels", "Scene Hierarchy", Icon::Hierarchy, front("Scene Hierarchy"), "Bring the entities of the scene to the front" },
				{ "Panels", "Properties", Icon::List, front("Properties"), "Bring the components of the entity to the front" },
				{ "Panels", "Content Browser", Icon::Folder, front("Content Browser"), "Bring the files of the project to the front" },
				{ "Panels", "Settings", Icon::Settings, front("Settings"), "Bring rendering, physics and project settings to the front" },
				{ "Tools", "Console", Icon::Console, OnToggleConsole, "Messages, commands and terminals", KeysOf("Debug.ToggleConsole"), true, is(IsConsoleOpen) },
				{ "Tools", "Stats", Icon::Chart, OnToggleStats, "Time of each frame, CPU and GPU", KeysOf("Debug.ToggleStats"), true, is(IsStatsOpen) },
				{ "Tools", "Scene Cost", Icon::Search, OnToggleSceneCost, "What weighs the most in the scene", "", true, is(IsSceneCostOpen) },
				{ "Tools", "Timeline", Icon::Timeline, OnToggleTimeline, "Play and go along the animation of the selection", "", true, is(IsTimelineOpen) },
				{ "Tools", "Take a Picture...", Icon::EntityCamera, OnTakePicture, "The scene as the view shows it, in a PNG of the size you want" },
				{ "Editors", "UI Editor", Icon::Interface, OnOpenUIEditor, "Menus and the interface of the game" },
				{ "Editors", "Sequencer", Icon::AssetScene, OnOpenSequencer, "Cinematics: cameras, animations and events along time" },
				{ "Editors", "Animation Editor", Icon::AssetAnimation, m_OnOpenAnimationEditor, "Keys and curves of the actions" },
				{ "Editors", "Audio", Icon::AssetAudio, OnOpenAudio, "Mixer, events and Wwise" },
				{ "Editors", "Multiplayer", Icon::Link, OnOpenMultiplayer, "Players, traffic, what costs most, and a worse network to try the game with" },
			};
		}
		if (menu == "Build") return {
			{ "Code", "Open in Visual Studio", Icon::AssetScript, [] { if (!VisualStudio::Open()) LNX_LOG_WARN("There is no Visual Studio on this computer"); }, "The scripts, plugins and shaders of the project in one solution" },
			{ "Code", "Debug This Editor", Icon::Search, [] { if (!VisualStudio::Debug()) LNX_LOG_WARN("There is no Visual Studio on this computer"); }, "Visual Studio stops at the breakpoints of scripts and plugins while playing here" },
			{ "Game", "Build Profiles...", Icon::Package, OnCompileProject, "Compile the project into a game", KeysOf("Editor.CompileProject") },
		};
		if (menu == "Preferences") return {
			{ "", "Input Settings...", Icon::Keyboard, m_OnOpenInputSettings, "The keys of every action", KeysOf("Preferences.InputSettings") },
			{ "", "Outline & Colliders...", Icon::BoxSelect, m_OnOpenOutlinePreferences, "How the selection and the colliders are drawn" },
			{ "", "Job System Monitor", Icon::Chart, m_OnOpenJobSystemPanel, "What each thread is doing" },
		};
		if (menu == "Help") return {
			{ "", "Search Everything...", Icon::Search, OnSearch, "Commands, entities and files, by their name", KeysOf("Editor.Search") },
			{ "", "Keyboard Shortcuts", Icon::Keyboard, m_OnOpenInputSettings, "Every action and its keys" },
			{ "This Editor", "Copy What It Is", Icon::Info, [] { ImGui::SetClipboardText(("Lunex Editor, built " __DATE__ ", " + GraphicsText()).c_str()); }, "Its date and graphics, for a report of a problem" },
		};
		return {};
	}

	void MenuBarPanel::RenderMenu(const char* menu) {
		namespace Menu = UI::ContextMenu;
		if (!Menu::BeginInBar(menu)) return;
		std::function<void()> run;
		const std::string kind = menu;
		std::string section;
		bool first = true;
		for (const MenuEntry& entry : GetEntries(kind)) {
			if (entry.Section != section || first) {
				if (!first) ImGui::Separator();
				section = entry.Section;
				if (!section.empty()) Menu::Section(section.c_str());
				first = false;
			}
			const char* keys = entry.Shortcut.empty() ? nullptr : entry.Shortcut.c_str();
			const bool pressed = entry.Checked ? Menu::CheckItem(entry.Name.c_str(), entry.Symbol, *entry.Checked, keys) : Menu::Item(entry.Name.c_str(), entry.Symbol, keys, entry.Enabled);
			if (pressed) run = entry.Run;
			if (kind == "File" && entry.Name == "Open Project..." && GetRecentProjects && Menu::BeginSubmenu("Open Recent", UI::Icon::History)) {
				const auto recent = GetRecentProjects();
				if (recent.empty()) ImGui::TextDisabled("None yet");
				for (const auto& project : recent) {
					const std::string name = project.parent_path().filename().string();
					if (Menu::Item((name + "##" + project.string()).c_str(), UI::Icon::Folder)) run = [this, project] { if (OnOpenRecentProject) OnOpenRecentProject(project); };
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", project.string().c_str());
				}
				Menu::EndSubmenu();
			}
		}
		if (kind == "Preferences") {
			if (Menu::BeginSubmenu("Code Editor", UI::Icon::AssetScript)) {
				const VisualStudio::Install* used = VisualStudio::Current();
				if (!used) ImGui::TextDisabled("No Visual Studio: files open with their program");
				for (const VisualStudio::Install& i : VisualStudio::Installed())
					if (ImGui::MenuItem(i.Name.c_str(), nullptr, &i == used)) VisualStudio::Choose(i.Major);
				Menu::EndSubmenu();
			}
			if (Menu::BeginSubmenu("Theme", UI::Icon::Palette)) {
				for (const auto& theme : UI::Theme::GetPresets())
					if (ImGui::MenuItem(theme.Name.c_str(), nullptr, theme.Name == UI::Theme::GetCurrent().Name)) UI::Theme::SetCurrent(theme.Name);
				Menu::EndSubmenu();
			}
		}
		else if (kind == "View") RenderLayouts();
		else if (kind == "Help") {
			ImGui::TextDisabled("Lunex Editor, built %s", __DATE__);
			ImGui::TextDisabled("%s", GraphicsText().c_str());
		}
		Menu::EndInBar();
		if (run) run();   // (after the menu: it may open a window or change what the menu shows)
	}

	void MenuBarPanel::RenderLayouts() {
		namespace Menu = UI::ContextMenu;
		ImGui::Separator();
		if (!Menu::BeginSubmenu("Layout", UI::Icon::Interface)) return;
		Menu::Section("Made for You");
		for (const EditorLayouts::Builtin& b : EditorLayouts::GetBuiltins()) {
			if (Menu::Item(b.Name, UI::Icon::Grid)) EditorLayouts::Use(b.Name);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", b.About);
		}
		const std::vector<std::string> saved = EditorLayouts::GetSaved();
		if (!saved.empty()) {
			ImGui::Separator();
			Menu::Section("Yours");
			for (const std::string& name : saved) {
				ImGui::PushID(name.c_str());
				if (Menu::BeginSubmenu(name.c_str(), UI::Icon::Interface)) {
					if (Menu::Item("Use It", UI::Icon::Grid)) EditorLayouts::Use(name);
					if (Menu::DangerItem("Delete", UI::Icon::Trash)) EditorLayouts::Remove(name);
					Menu::EndSubmenu();
				}
				ImGui::PopID();
			}
		}
		ImGui::Separator();
		Menu::Section("Now");
		if (Menu::Item("Dock the Loose Windows", UI::Icon::BoxSelect)) EditorLayouts::DockLoose();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Every window that floats goes to its place, the rest stays as it is");
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 11.0f);
		const bool enter = ImGui::InputTextWithHint("##LayoutName", "Keep this one as...", m_LayoutName, sizeof(m_LayoutName), ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::SameLine();
		if ((ImGui::Button("Save##Layout") || enter) && EditorLayouts::Save(m_LayoutName, m_LayoutError)) {
			m_LayoutName[0] = '\0';
			m_LayoutError.clear();
		}
		if (!m_LayoutError.empty()) UI::TextColored(UI::Colors::Danger(), "%s", m_LayoutError.c_str());
		Menu::EndSubmenu();
	}

	void MenuBarPanel::RenderPluginsMenu() {
		using namespace UI;
		if (!ContextMenu::BeginInBar("Plugins")) return;
		if (ContextMenu::Item("Plugin Manager...", Icon::Plugin) && OnOpenPlugins) OnOpenPlugins();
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
		ContextMenu::EndInBar();
		if (run) run();   // (after the menu: it may change the list)
	}

	// ============================================================================
	// STATUS INFO (Scene & Project names)
	// ============================================================================

	void MenuBarPanel::RenderStatusInfo() {
		using namespace UI;

		// At the right: the project and the box that finds everything. The scene in the middle, when there is room
		const float start = ImGui::GetCursorPosX(), room = ImGui::GetContentRegionAvail().x, bar = ImGui::GetFrameHeight();
		const float project = ImGui::CalcTextSize(m_ProjectName.c_str()).x, scene = ImGui::CalcTextSize(m_SceneName.c_str()).x;
		const std::string keys = KeysOf("Editor.Search");
		const char* hint = "Search everything";
		const float size = ImGui::GetFontSize(), keysWidth = ImGui::CalcTextSize(keys.c_str()).x;
		const float box = size + ImGui::CalcTextSize(hint).x + keysWidth + 44.0f;
		const float right = start + room - project - 14.0f;
		const float search = right - box - 22.0f;
		const float middle = ImGui::GetWindowWidth() * 0.5f - scene * 0.5f;

		if (middle > start + 10.0f && middle + scene < search - 20.0f) {
			ImGui::SetCursorPosX(middle);
			ScopedColor sceneColor(ImGuiCol_Text, MenuBarStyle::SceneNameColor());
			ImGui::TextUnformatted(m_SceneName.c_str());
			ImGui::SameLine();
		}
		if (OnSearch && search > start + 10.0f) {
			ImGui::SetCursorPosX(search);
			const ImVec2 at = ImGui::GetCursorScreenPos();
			const float height = size + 12.0f, top = ImGui::GetWindowPos().y + (bar - height) * 0.5f;
			ImGui::SetCursorScreenPos(ImVec2(at.x, top));
			if (ImGui::InvisibleButton("##SearchEverything", ImVec2(box, height))) OnSearch();
			const bool hovered = ImGui::IsItemHovered();
			ImDrawList* list = ImGui::GetWindowDrawList();
			list->AddRectFilled(ImVec2(at.x, top), ImVec2(at.x + box, top + height), ImGui::GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), 6.0f);
			list->AddRect(ImVec2(at.x, top), ImVec2(at.x + box, top + height), ImGui::GetColorU32(ImGuiCol_Border), 6.0f);
			DrawIcon(list, Icon::Search, ImVec2(at.x + 9.0f, top + 6.0f), size, ImGui::GetColorU32(ImGuiCol_TextDisabled));
			list->AddText(ImVec2(at.x + size + 17.0f, top + 6.0f), ImGui::GetColorU32(hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled), hint);
			list->AddText(ImVec2(at.x + box - keysWidth - 9.0f, top + 6.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.7f), keys.c_str());
			ImGui::SameLine();
			ImGui::SetCursorPosY(0.0f);
		}
		if (right > start + 10.0f) {
			ImGui::SetCursorPosX(right);
			ScopedColor projectColor(ImGuiCol_Text, MenuBarStyle::ProjectNameColor());
			ImGui::TextUnformatted(m_ProjectName.c_str());
		}
	}

} // namespace Lunex