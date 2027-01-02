/**
 * @file ContentBrowserPanel.cpp
 * @brief Layout, menus and input of the asset browser
 */

#include "stpch.h"
#include "Panels/Nature/NaturePanel.h"
#include "Panels/Hair/HairStudioPanel.h"
#include "Panels/Simulation/SimulationPanel.h"
#include "ContentBrowserPanel.h"
#include "ShaderTemplates.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"
#include "UI/Components/MessageDialog.h"
#include "Utils/PlatformUtils.h"
#include "Project/ProjectManager.h"
#include "Renderer/Style/ShaderFiles.h"
#include "UI/Controls/PropertyFields.h"
#include "AssetFileOperations.h"
#include "AssetFileTypes.h"

#include "Panels/BlueprintEditorPanel.h"
#include "Panels/Geometry/GeometryNodesPanel.h"
#include "Panels/AnimGraphPanel.h"
#include "Panels/BehaviorTreePanel.h"
#include "Panels/DataTablePanel.h"
#include "Panels/Sequencer/SequencerPanel.h"
#include "Panels/AudioEditorPanel.h"
#include "Panels/SoundGraphPanel.h"
#include "Panels/MusicEditorPanel.h"
#include "Events/Event.h"
#include "Events/FileDropEvent.h"
#include "Audio/AudioAsset.h"
#include "Assets/Mesh/MeshImporter.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iterator>
#include <sstream>
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

namespace Lunex {

	const std::filesystem::path g_AssetPath = "assets";

	namespace {
		namespace PanelColors {
			constexpr UI::Color WindowBg(0.108f, 0.108f, 0.108f, 1.0f);
			constexpr UI::Color Border(0.084f, 0.084f, 0.084f, 1.0f);
			constexpr UI::Color SidebarBg(0.096f, 0.096f, 0.096f, 1.0f);
			constexpr UI::Color FileGridBg(0.132f, 0.132f, 0.132f, 1.0f);
			constexpr UI::Color BottomBarBg(0.084f, 0.084f, 0.084f, 1.0f);
		}

		bool IsSound(const std::filesystem::path& path) {
			const std::string ext = AssetFileTypes::Extension(path);
			return ext == ".luaudio" || AudioAsset::IsAudioFile(ext);
		}

		// m:ss.t
		std::string FormatDuration(float seconds) {
			const int tenths = static_cast<int>(seconds * 10.0f + 0.5f);
			char text[32];
			snprintf(text, sizeof(text), "%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
			return text;
		}
	}

	ContentBrowserPanel::ContentBrowserPanel() {
		SetRootDirectory(g_AssetPath);
	}

	void ContentBrowserPanel::SetRootDirectory(const std::filesystem::path& directory) {
		m_Navigator.Reset(directory);
		m_Thumbnails.SetAssetRoot(directory);
		m_Thumbnails.Clear();
		StopSound();
		m_Waveforms.Clear();
		m_Selection.Clear();
		m_Listing.Invalidate();
	}

	void ContentBrowserPanel::RefreshAllThumbnails() {
		m_Thumbnails.Clear();
		m_Waveforms.Clear();
		m_Listing.Invalidate();
		LNX_LOG_INFO("Refreshed all Content Browser thumbnails");
	}

	// ============================================================================
	// LAYOUT
	// ============================================================================

	void ContentBrowserPanel::OnImGuiRender() {
		using namespace UI;
		ScopedColor panelColors({
			{ImGuiCol_WindowBg, PanelColors::WindowBg},
			{ImGuiCol_ChildBg, PanelColors::WindowBg},
			{ImGuiCol_Border, PanelColors::Border},
			{ImGuiCol_BorderShadow, Color(0.0f, 0.0f, 0.0f, 0.6f)}
		});
		ScopedStyle windowPadding(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

		DrawDeleteDialog();
		if (!BeginPanel("Content Browser")) {
			EndPanel();
			return;
		}

		// Clicking another panel drops the selection
		const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		if (focused) Shortcuts::Activate(ShortcutScope::ContentBrowser);
		if (m_WasFocused && !focused && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) m_Selection.Clear();
		m_WasFocused = focused;

		RenderTopBar();
		{
			ScopedStyle itemSpacing(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
			const ImVec2 avail = ImGui::GetContentRegionAvail();
			{
				ScopedColor sidebarBg(ImGuiCol_ChildBg, PanelColors::SidebarBg);
				if (BeginChild("Sidebar", Size(m_Preferences.SidebarWidth, avail.y), false)) RenderSidebar();
				EndChild();
			}
			// Shadow on the right of the sidebar
			ImDrawList* drawList = ImGui::GetWindowDrawList();
			const ImVec2 sidebarMax = ImGui::GetItemRectMax();
			for (int i = 0; i < 6; i++) {
				const float alpha = (1.0f - i / 6.0f) * 0.25f;
				drawList->AddRectFilled(ImVec2(sidebarMax.x + i, sidebarMax.y - avail.y), ImVec2(sidebarMax.x + i + 1, sidebarMax.y),
					IM_COL32(0, 0, 0, static_cast<int>(alpha * 255)));
			}
			SameLine();
			VerticalSplitter("##ContentSplitter", m_Preferences.SidebarWidth, MinSidebarWidth, MaxSidebarWidth, avail.y);
			SameLine();
			{
				ScopedColor gridBg(ImGuiCol_ChildBg, PanelColors::FileGridBg);
				if (BeginChild("FileGrid", Size(0, avail.y), false)) RenderFileGrid();
				EndChild();
			}
		}
		if (m_OpenCreatePicker) OpenPopup("CreateAsset");
		m_OpenCreatePicker = false;
		RenderCreatePicker();
		EndPanel();
	}

	void ContentBrowserPanel::RenderTopBar() {
		UI::NavigationBarState state;
		state.root = m_Navigator.Root();
		state.current = m_Navigator.Current();
		state.canGoBack = m_Navigator.CanGoBack();
		state.canGoForward = m_Navigator.CanGoForward();
		state.searchBuffer = m_SearchBuffer;
		state.searchBufferSize = sizeof(m_SearchBuffer);
		state.view = &m_Preferences.View;

		UI::NavigationBarCallbacks callbacks;
		callbacks.onCreate = [this] { m_OpenCreatePicker = true; };
		callbacks.onImport = [this] { ImportFiles(); };
		callbacks.onBack = [this] { NavigateBack(); };
		callbacks.onForward = [this] { NavigateForward(); };
		callbacks.onUp = [this] { NavigateUp(); };
		callbacks.onRefresh = [this] { RefreshAllThumbnails(); };
		callbacks.onNavigate = [this](const std::filesystem::path& path) { OpenFolder(path); };
		m_NavigationBar.Render(state, callbacks);
	}

	void ContentBrowserPanel::RenderSidebar() {
		UI::DirectoryTreeCallbacks callbacks;
		callbacks.onDirectorySelected = [this](const std::filesystem::path& path) { OpenFolder(path); };
		callbacks.onSingleItemDropped = [this](const std::filesystem::path& target, const void* data, size_t) {
			AssetFiles::MoveInto(target, { static_cast<const ContentBrowserPayload*>(data)->FilePath });
			m_Listing.Invalidate();
		};
		callbacks.onFilesDropped = [this](const std::filesystem::path& target, const std::string& data) { MoveDroppedItems(target, data); };
		callbacks.listFolders = [this, now = ImGui::GetTime()](const std::filesystem::path& folder, const std::function<void(const std::filesystem::path&, bool)>& add) {
			for (const FolderEntry& entry : m_Listing.Folders(folder, now)) add(entry.Path, entry.HasFolders);
		};
		m_DirectoryTree.Render(m_Navigator.Root(), "Assets", m_Navigator.Current(), callbacks);
	}

	void ContentBrowserPanel::RenderFileGrid() {
		using namespace UI;
		m_FileGrid.GetStyle().thumbnailSize = m_Preferences.ThumbnailSize;
		m_FileGrid.GetStyle().view = m_Preferences.View;
		const bool list = m_Preferences.View == FileGridView::List;

		ScopedStyle padding(ImGuiStyleVar_WindowPadding, list ? ImVec2(0.0f, 4.0f) : ImVec2(16.0f, 14.0f));
		if (BeginChild("FileGridContent", Size(0, -26), false, ImGuiWindowFlags_AlwaysUseWindowPadding)) {
			m_IsHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);

			const std::vector<DirectoryEntry> entries = VisibleEntries();
			std::vector<std::filesystem::path> visible;
			visible.reserve(entries.size());
			for (const DirectoryEntry& entry : entries) visible.push_back(entry.Path);
			m_VisibleCount = entries.size();
			FileGridCallbacks callbacks;
			callbacks.onItemClicked = [this, &visible](const std::filesystem::path& path) {
				m_Selection.Click(path, ImGui::GetIO().KeyCtrl, ImGui::GetIO().KeyShift, visible);
			};
			callbacks.onItemDoubleClicked = [this](const std::filesystem::path& path) {
				if (std::filesystem::is_directory(path)) OpenFolder(path);
				else OpenAsset(path);
			};
			callbacks.onItemRightClicked = [this](const std::filesystem::path& path) {
				m_Selection.Focus(path);
				m_MenuTarget = path;
				m_OpenItemMenu = true;
			};
			callbacks.onItemDropped = [this](const std::filesystem::path& target, const void* data, size_t) {
				AssetFiles::MoveInto(target, { static_cast<const ContentBrowserPayload*>(data)->FilePath });
				m_Listing.Invalidate();
			};
			callbacks.onMultiItemDropped = [this](const std::filesystem::path& target, const std::string& data) { MoveDroppedItems(target, data); };
			callbacks.onEmptySpaceClicked = [this]() { m_Selection.Clear(); };
			callbacks.onEmptySpaceRightClicked = [this]() { m_OpenFolderMenu = true; };
			callbacks.onItemNamed = [this](const std::filesystem::path& path, const std::optional<std::string>& name) { EndRename(path, name); };
			callbacks.onItemPlay = [this](const std::filesystem::path& path) { ToggleSound(path); };

			// Space auditions the selected sound
			if (m_IsHovered && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) &&
				ImGui::IsKeyPressed(ImGuiKey_Space, false) && m_Selection.Count() == 1) {
				const std::filesystem::path selected = m_Selection.Paths().front();
				if (IsSound(selected) && !std::filesystem::is_directory(selected)) ToggleSound(selected);
			}

			m_HoveredFolder = m_FileGrid.Render(BuildFileGridItems(entries), m_Selection.Items(), callbacks).hoveredFolder;
			if (entries.empty()) {
				const char* message = m_SearchBuffer[0] ? "Nothing matches the search" : "Empty folder: drop files here, or create something with + New";
				const ImVec2 size = ImGui::CalcTextSize(message);
				ImGui::SetCursorPos(ImVec2((ImGui::GetWindowWidth() - size.x) * 0.5f, ImGui::GetCursorPosY() + 40.0f));
				ImGui::TextDisabled("%s", message);
			}

			if (m_OpenFolderMenu) OpenPopup("FolderContextMenu");
			if (m_OpenItemMenu) OpenPopup("ItemContextMenu");
			m_OpenFolderMenu = m_OpenItemMenu = false;
			if (ContextMenu::Begin("FolderContextMenu")) {
				RenderFolderMenu();
				ContextMenu::End();
			}
			if (!m_MenuTarget.empty() && ContextMenu::Begin("ItemContextMenu")) {
				RenderItemMenu(m_MenuTarget);
				ContextMenu::End();
			}
		}
		EndChild();
		RenderBottomBar();
	}

	void ContentBrowserPanel::RenderBottomBar() {
		using namespace UI;
		// Shadow above the bar
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		const ImVec2 start = ImGui::GetCursorScreenPos();
		for (int i = 0; i < 3; i++) {
			const float alpha = (1.0f - i / 3.0f) * 0.3f;
			drawList->AddRectFilled(ImVec2(start.x, start.y - i), ImVec2(start.x + ImGui::GetContentRegionAvail().x, start.y - i + 1),
				IM_COL32(0, 0, 0, static_cast<int>(alpha * 255)));
		}

		ScopedColor barColors({
			{ImGuiCol_ChildBg, PanelColors::BottomBarBg},
			{ImGuiCol_FrameBg, Color(0.117f, 0.117f, 0.117f, 1.0f)},
			{ImGuiCol_SliderGrab, Color(0.251f, 0.251f, 0.251f, 1.0f)},
			{ImGuiCol_SliderGrabActive, Colors::Primary()}
		});
		if (BeginChild("BottomBar", Size(0, 0), false)) {
			// Item count on the left, card size on the right
			ImGui::SetCursorPos(ImVec2(12.0f, 5.0f));
			const size_t selected = m_Selection.Count();
			if (selected > 0) ImGui::TextDisabled("%zu items  |  %zu selected", m_VisibleCount, selected);
			else if (m_SearchBuffer[0] && m_VisibleCount >= DirectoryListing::kMostFound) ImGui::TextDisabled("first %zu found: type more to narrow it down", m_VisibleCount);
			else ImGui::TextDisabled(m_SearchBuffer[0] ? "%zu found" : "%zu items", m_VisibleCount);
			if (m_Preferences.View == FileGridView::Grid) {
				const float width = 150.0f;
				ImGui::SetCursorPos(ImVec2(ImGui::GetWindowWidth() - width - 34.0f, 6.0f));
				DrawIcon(ImGui::GetWindowDrawList(), Icon::Grid, ImGui::GetCursorScreenPos(), 13.0f, Colors::TextMuted().ToImU32());
				ImGui::SetCursorPos(ImVec2(ImGui::GetWindowWidth() - width - 12.0f, 3.0f));
				ImGui::SetNextItemWidth(width);
				UI::SliderFloat("##Size", &m_Preferences.ThumbnailSize, 64.0f, 192.0f, "");
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Card size");
			}
		}
		EndChild();
	}

	// ============================================================================
	// ITEMS
	// ============================================================================

	std::vector<DirectoryEntry> ContentBrowserPanel::VisibleEntries() {
		// The search looks in the open folder and everything below it
		if (m_SearchBuffer[0]) return m_Listing.Search(m_Navigator.Current(), m_SearchBuffer, ImGui::GetTime());
		return m_Listing.Get(m_Navigator.Current(), ImGui::GetTime());
	}

	std::vector<std::filesystem::path> ContentBrowserPanel::VisiblePaths() {
		std::vector<std::filesystem::path> paths;
		for (const DirectoryEntry& entry : VisibleEntries()) paths.push_back(entry.Path);
		return paths;
	}

	std::vector<UI::FileGridItem> ContentBrowserPanel::BuildFileGridItems(const std::vector<DirectoryEntry>& entries) {
		m_Thumbnails.BeginFrame(m_PauseThumbnails);
		if (m_Sounding && !AudioEngine::IsPlaying(m_Sounding)) StopSound();   // it ended, or something else stopped it
		std::vector<UI::FileGridItem> items;
		items.reserve(entries.size());
		for (const DirectoryEntry& entry : entries) {
			const AssetFileTypes::AssetType& type = entry.IsDirectory ? AssetFileTypes::FolderTypeOf(entry.Path) : AssetFileTypes::TypeOf(entry.Path);
			UI::FileGridItem item;
			item.path = entry.Path;
			item.name = entry.IsDirectory ? entry.Path.filename().string() : AssetFileTypes::DisplayName(entry.Path);
			item.isDirectory = entry.IsDirectory;
			item.typeLabel = entry.IsDirectory ? AssetFileTypes::FolderType().Label : type.Label;
			item.hasContents = entry.IsDirectory && entry.ChildCount > 0;
			item.icon = type.Icon;
			item.typeColor = type.Color;
			item.detail = entry.IsDirectory ? std::to_string(entry.ChildCount) + (entry.ChildCount == 1 ? " item" : " items")
				: DirectoryListing::FormatSize(entry.Size);
			item.isSound = !entry.IsDirectory && IsSound(entry.Path);
			if (item.isSound) {
				if (const auto wave = m_PauseThumbnails ? nullptr : m_Waveforms.Get(entry.Path)) {
					item.waveform = std::shared_ptr<const std::vector<glm::vec2>>(wave, &wave->Columns);
					item.detail += "  " + FormatDuration(wave->Seconds);
				}
				if (m_Sounding && entry.Path == m_SoundingPath) {
					const float length = AudioEngine::GetDuration(m_Sounding);   // 0 while it loads
					item.playing = length > 0.0f ? std::clamp(AudioEngine::GetTime(m_Sounding) / length, 0.0f, 1.0f) : 0.0f;
				}
			}
			// Found by the search somewhere below: say where
			if (m_SearchBuffer[0] && entry.Path.parent_path() != m_Navigator.Current()) {
				const std::string where = entry.Path.parent_path().lexically_relative(m_Navigator.Current()).generic_string();
				item.detail = entry.IsDirectory ? "in " + where : item.detail + "  in " + where;
			}
			if (!entry.IsDirectory) item.thumbnail = m_Thumbnails.Get(entry.Path);
			item.isWide = AssetFileTypes::IsHDR(AssetFileTypes::Extension(entry.Path)) && item.thumbnail;
			items.push_back(std::move(item));
		}
		return items;
	}

	void ContentBrowserPanel::ToggleSound(const std::filesystem::path& path) {
		const bool same = m_Sounding && path == m_SoundingPath && AudioEngine::IsPlaying(m_Sounding);
		StopSound();
		if (same) return;
		AudioPlayParams params;
		params.Preview = true;
		params.Loop = false;   // a looping one would go on after leaving its folder
		// Absolute: a relative one would be looked up inside the assets of the project
		m_Sounding = AudioEngine::Play(std::filesystem::absolute(path).string(), params);
		if (m_Sounding) m_SoundingPath = path;
	}

	void ContentBrowserPanel::StopSound() {
		if (m_Sounding) AudioEngine::Stop(m_Sounding, 0.02f);
		m_Sounding = 0;
		m_SoundingPath.clear();
	}

	// ============================================================================
	// MENUS
	// ============================================================================

	namespace {
		// What can be created. Each one makes its file with a name of its own, that is changed in place
		struct AssetKind {
			const char* Category;
			const char* Name;
			const char* Help;
			const char* File;          // like the ones it makes, for its colour ("" a folder)
			UI::Icon Icon;
			std::filesystem::path(*Make)(const std::filesystem::path& folder);
			bool Opens;                // in its editor, once named
		};

		std::filesystem::path CreateShader(const std::filesystem::path& folder, std::string_view from) {
			for (const auto& t : ShaderTemplates::All()) if (t.Name == from) return ShaderTemplates::CreateIn(folder, t);
			return {};
		}

		constexpr AssetKind kAssetKinds[] = {
			{ "Basic", "Folder", "To keep things in order", "", UI::Icon::Folder,
				[](const std::filesystem::path& folder) { return AssetFiles::CreateFolder(folder, AssetFiles::UniquePath(folder, "New Folder", "", AssetFiles::NumberStyle::Parenthesized).filename().string()); }, false },
			{ "Basic", "Scene", "A level, with a camera and a sun", "a.lunex", UI::Icon::AssetScene, AssetFiles::CreateScene, false },
			{ "Basic", "Material", "How a surface looks, made with nodes", "a.lumat", UI::Icon::AssetMaterial, AssetFiles::CreateMaterial, true },
			{ "Look", "Lighting Shader", "How the light looks on everything: write your own style", "a.lushader", UI::Icon::AssetShader, [](const std::filesystem::path& folder) { return CreateShader(folder, "New Lighting"); }, true },
			{ "Look", "Surface Shader", "A material written in code: colour, relief, light it gives off", "a.lushader", UI::Icon::AssetShader, [](const std::filesystem::path& folder) { return CreateShader(folder, "New Surface"); }, true },
			{ "Look", "Effect Shader", "Changes the finished image: outlines, colours, distortions", "a.lushader", UI::Icon::AssetShader, [](const std::filesystem::path& folder) { return CreateShader(folder, "New Effect"); }, true },
			{ "Logic", "Script", "Behaviour written in C++", "a.cpp", UI::Icon::AssetScript, AssetFiles::CreateScript, false },
			{ "Logic", "Blueprint", "Behaviour made with nodes", "a.lublueprint", UI::Icon::AssetBlueprint, AssetFiles::CreateBlueprint, true },
			{ "Logic", "Behavior Tree", "What a character decides to do", "a.lubehavior", UI::Icon::Hierarchy, [](const std::filesystem::path& folder) { return BehaviorTreePanel::CreateIn(folder); }, true },
			{ "Logic", "Data Table", "Rows of values for the game: weapons, enemies, prices", "a.ludata", UI::Icon::List, [](const std::filesystem::path& folder) { return DataTablePanel::CreateIn(folder); }, true },
			{ "Geometry", "Nature", "A tree, a flower, a rock, a crystal... from a preset or part by part", "a.lunature", UI::Icon::Child, [](const std::filesystem::path& folder) { return NaturePanel::CreateIn(folder); }, true },
			{ "Geometry", "Hairstyle", "Hair made with brushes: loose, tied, braids, dreadlocks", "a.luhair", UI::Icon::Wind, [](const std::filesystem::path& folder) { return HairStudioPanel::CreateIn(folder); }, true },
			{ "Effects", "Simulation", "Fire, smoke, explosions and liquids made with nodes", "a.lusim", UI::Icon::Burst, [](const std::filesystem::path& folder) { return SimulationPanel::CreateIn(folder); }, true },
			{ "Geometry", "Geometry Nodes", "Makes meshes, landscapes and particles with nodes", "a.lugeo", UI::Icon::EntityMesh, AssetFiles::CreateGeometryNodes, true },
			{ "Animation", "Animation Graph", "Which animation plays, and how it passes to the next", "a.luanimgraph", UI::Icon::AssetAnimation, [](const std::filesystem::path& folder) { return AnimGraphPanel::CreateIn(folder); }, true },
			{ "Animation", "Sequence", "A cutscene on a timeline", "a.lusequence", UI::Icon::Play, [](const std::filesystem::path& folder) { return SequencerPanel::CreateIn(folder); }, true },
			{ "Audio", "Audio Asset", "Sounds that vary every time they play", "a.luaudio", UI::Icon::AssetAudio, AssetFiles::CreateAudioAsset, true },
			{ "Audio", "Sound Graph", "Which sounds play, when and how, made with nodes", "a.luaudio", UI::Icon::AssetAudio, [](const std::filesystem::path& folder) { return SoundGraphPanel::CreateIn(folder); }, true },
			{ "Audio", "Music", "Music in layers that follows the game", "a.lumusic", UI::Icon::AssetAudio, [](const std::filesystem::path& folder) { return MusicEditorPanel::CreateIn(folder); }, true },
		};
		constexpr size_t kInFolderMenu = 5;   // the first ones, without opening the picker

		ImU32 ColorOf(const AssetKind& kind) {
			return (*kind.File ? AssetFileTypes::TypeOf(kind.File) : AssetFileTypes::FolderType()).Color.ToImU32();
		}
	}

	void ContentBrowserPanel::RenderCreatePicker() {
		if (!UI::PickerMenu::Begin("CreateAsset")) return;
		std::vector<UI::PickerItem> items;
		for (size_t i = 0; i < std::size(kAssetKinds); i++) {
			const AssetKind& kind = kAssetKinds[i];
			items.push_back({ kind.Category, kind.Name, kind.Help, kind.Icon, ColorOf(kind), [this, i] { Create(i); } });
		}
		UI::PickerMenu::Draw("CreateAsset", "What do you want to create here?", items);
		UI::PickerMenu::End();
	}

	void ContentBrowserPanel::Create(size_t kind) {
		m_SearchBuffer[0] = '\0';   // it would hide the new one
		const std::filesystem::path path = kAssetKinds[kind].Make(m_Navigator.Current());
		m_Listing.Invalidate();
		if (path.empty()) return;
		m_Created = path;
		m_OpenCreated = kAssetKinds[kind].Opens;
		BeginRename(path);
	}

	void ContentBrowserPanel::ImportFiles() {
		const std::vector<std::string> files = FileDialogs::OpenFiles(
			"Everything Lunex reads\0*.fbx;*.gltf;*.glb;*.obj;*.dae;*.blend;*.stl;*.ply;*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.hdr;*.exr;*.wav;*.mp3;*.ogg;*.flac;*.ttf;*.otf\0All files\0*.*\0", "Import into this folder");
		if (!files.empty()) ImportInto(m_Navigator.Current(), files);
	}

	void ContentBrowserPanel::RenderFolderMenu() {
		using namespace UI;
		const std::filesystem::path folder = m_Navigator.Current();
		ContextMenu::Header(Icon::Folder, AssetFileTypes::FolderTypeOf(folder).Color.ToImU32(),
			folder == m_Navigator.Root() ? "Assets" : folder.filename().string(), std::to_string(m_VisibleCount) + (m_VisibleCount == 1 ? " item" : " items"));
		ContextMenu::Section("Create");
		for (size_t i = 0; i < kInFolderMenu; i++) if (ContextMenu::Item(kAssetKinds[i].Name, kAssetKinds[i].Icon)) Create(i);
		if (ContextMenu::Item("More...", Icon::Plus)) m_OpenCreatePicker = true;
		ImGui::Separator();
		if (ContextMenu::Item("Import...", Icon::File)) ImportFiles();
		if (ContextMenu::Item("Paste", Icon::Duplicate, "Ctrl+V", m_Clipboard.CanPaste())) PasteItems();
		if (ContextMenu::Item("Show in Explorer", Icon::FolderOpen)) AssetFiles::ShowInExplorer(folder, false);
		if (ContextMenu::Item("Refresh", Icon::Refresh)) RefreshAllThumbnails();
	}

	void ContentBrowserPanel::RenderItemMenu(const std::filesystem::path& path) {
		using namespace UI;
		const bool single = m_Selection.Count() <= 1;
		const std::string ext = AssetFileTypes::Extension(path);
		const bool folder = std::filesystem::is_directory(path);
		const AssetFileTypes::AssetType& type = folder ? AssetFileTypes::FolderTypeOf(path) : AssetFileTypes::TypeOf(path);
		if (single) ContextMenu::Header(type.Icon, type.Color.ToImU32(), folder ? path.filename().string() : AssetFileTypes::DisplayName(path), folder ? AssetFileTypes::FolderType().Label : type.Label);
		else ContextMenu::Header(Icon::Grid, Colors::Primary().ToImU32(), std::to_string(m_Selection.Count()) + " items", "What it is done goes for all of them");

		if (single && ContextMenu::Item("Open", folder ? Icon::FolderOpen : type.Icon)) {
			if (folder) OpenFolder(path);
			else OpenAsset(path);
		}
		if (single && ext == ".lunex" && ContextMenu::Item("Set as start scene", Icon::JumpStart)) SetAsStartScene(path);
		if (single && ext == ".lushader") {
			const Ref<ShaderFile> file = ShaderFiles::Get(UI::StoredAssetPath(path));
			if (file && file->Last() && file->Last()->Kind == ShaderKind::Surface && ContextMenu::Item("Make Material", Icon::AssetMaterial)) {
				if (const auto made = AssetFiles::CreateMaterialFromShader(path); !made.empty()) { ProjectManager::RefreshAssetDatabase(); Reveal(made); }
			}
		}
		if (single && ext == ".lumesh") {
			if (ContextMenu::Item("Create Prefab", Icon::AssetPrefab)) AssetFiles::CreatePrefabFromMesh(path, m_Navigator.Root() / "Prefabs");
			if (ContextMenu::Item("Reimport...", Icon::Refresh) && m_OnMeshReimport) m_OnMeshReimport(path);
		}
		const std::vector<std::filesystem::path> models = single ? std::vector<std::filesystem::path>{ path } : m_Selection.Paths();
		if (std::all_of(models.begin(), models.end(), MeshImporter::IsSupported) && ContextMenu::Item("Import as Mesh Asset...", Icon::EntityMesh) && m_OnModelImport)
			m_OnModelImport(models);
		if (std::all_of(models.begin(), models.end(), [](const auto& f) { return AudioAsset::IsAudioFile(AssetFileTypes::Extension(f)); })
			&& ContextMenu::Item(single ? "Create Audio Asset" : "Create Audio Asset with these sounds", Icon::AssetAudio)) {
			const auto created = AudioEditorPanel::CreateFromFiles(models);
			m_Listing.Invalidate();
			if (!created.empty()) {
				m_Selection.Focus(created);
				if (auto* editor = AudioEditorPanel::Get()) editor->Open(created);
			}
		}

		ImGui::Separator();
		if (single && ContextMenu::Item("Rename", Icon::Pencil, "F2")) BeginRename(path);
		if (single && ContextMenu::Item("Duplicate", Icon::Duplicate, "Ctrl+D")) DuplicateSelectedItem();
		if (ContextMenu::Item("Copy", Icon::File, "Ctrl+C")) CopySelectedItems();
		if (single) {
			if (ContextMenu::Item("Copy path", Icon::Link)) ImGui::SetClipboardText(path.lexically_relative(m_Navigator.Root()).generic_string().c_str());
			if (m_SearchBuffer[0] && ContextMenu::Item("Go to its folder", Icon::Folder)) {
				OpenFolder(path.parent_path());
				m_Selection.Focus(path);
			}
			if (ContextMenu::Item("Show in Explorer", Icon::FolderOpen)) AssetFiles::ShowInExplorer(path, true);
		}
		ImGui::Separator();
		if (ContextMenu::DangerItem("Delete", Icon::Trash, "Del")) {
			DeleteItems(m_Selection.Paths());
			m_MenuTarget.clear();
		}
	}

	// ============================================================================
	// ACTIONS
	// ============================================================================

	void ContentBrowserPanel::OpenFolder(const std::filesystem::path& directory) {
		m_SearchBuffer[0] = '\0';
		if (m_Navigator.Open(directory)) m_Selection.Clear();
	}

	void ContentBrowserPanel::OpenAsset(const std::filesystem::path& path) {
		const std::string ext = AssetFileTypes::Extension(path);
		if (ext == ".luanim") {
			if (m_OnAnimationOpen) m_OnAnimationOpen(path);
		}
		else if (ext == ".lublueprint") {
			if (auto* editor = BlueprintEditorPanel::Get()) editor->Open(path);
		}
		else if (ext == ".lugeo") {
			if (auto* editor = GeometryNodesPanel::Get()) editor->Open(path);
		}
		else if (ext == ".luanimgraph") {
			AnimGraphPanel::Open(path);
		}
		else if (ext == Nature::kAssetExtension) {
			NaturePanel::Open(path);
		}
		else if (ext == ".luhair") {
			HairStudioPanel::Open(path);
		}
		else if (ext == ".lusim") {
			SimulationPanel::Open(path);
		}
		else if (ext == ".lubehavior") {
			BehaviorTreePanel::Open(path);
		}
		else if (ext == DataTableExtension) {
			DataTablePanel::Open(path);
		}
		else if (ext == ".lusequence") {
			SequencerPanel::Open(path);
		}
		else if (ext == ".luaudio" || AudioAsset::IsAudioFile(ext)) {
			if (auto* editor = AudioEditorPanel::Get()) editor->Open(path);
		}
		else if (ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".inl" || ext == ".lushader" || ext == ".glsl") {
			AssetFiles::OpenCode(path);
		}
		else if (ext == ".lumusic") {
			if (auto* editor = MusicEditorPanel::Get()) editor->Open(path);
		}
		else if (ext == ".lumat") {
			if (m_OnMaterialOpen) m_OnMaterialOpen(path);
			else LNX_LOG_WARN("Material editor not connected - cannot open {0}", path.filename().string());
		}
		else if (ext == ".lunex") {
			if (m_OnSceneOpen) m_OnSceneOpen(path);
			else LNX_LOG_WARN("Scene opening not connected - cannot open {0}", path.filename().string());
		}
		else if (MeshImporter::IsSupported(path) && m_OnModelImport) {
			m_OnModelImport({ path });
		}
		else {
			AssetFiles::OpenWithSystem(path);
		}
	}

	// Written into the project file by ProjectAutosave
	void ContentBrowserPanel::SetAsStartScene(const std::filesystem::path& path) {
		const auto project = ProjectManager::GetActiveProject();
		if (!project) return;
		std::error_code error;
		const auto relative = std::filesystem::relative(path, project->GetAssetDirectory(), error);
		if (error || relative.empty() || *relative.begin() == "..") {
			LNX_LOG_WARN("The start scene has to be in the assets of the project: {0}", path.string());
			return;
		}
		project->GetConfig().StartScene = relative.generic_string();
		LNX_LOG_INFO("Start scene: {0}", relative.generic_string());
	}

	void ContentBrowserPanel::BeginRename(const std::filesystem::path& path) {
		m_Selection.Clear();
		m_Selection.Add(path);
		m_FileGrid.BeginRename(path, std::filesystem::is_directory(path) ? path.filename().string() : path.stem().string());
	}

	void ContentBrowserPanel::EndRename(const std::filesystem::path& path, const std::optional<std::string>& name) {
		const bool isNew = path == m_Created;
		std::filesystem::path result = path;
		const std::string extension = std::filesystem::is_directory(path) ? "" : path.extension().string();
		if (name && *name + extension != path.filename().string()) {
			if (!AssetFiles::IsValidName(*name)) LNX_LOG_WARN("\"{0}\" cannot be the name of a file", *name);
			else {
				StopSound();   // a streamed sound keeps its file open
				const auto renamed = isNew ? AssetFiles::NameNew(path, *name + extension) : AssetFiles::Rename(path, *name + extension);
				if (!renamed.empty()) {
					result = renamed;
					m_Thumbnails.Forget(path);
					m_Waveforms.Forget(path);
				}
				m_Listing.Invalidate();
			}
		}
		m_Selection.Clear();
		m_Selection.Add(result);
		if (!isNew) return;
		m_Created.clear();
		if (m_OpenCreated && std::filesystem::exists(result)) OpenAsset(result);
	}

	void ContentBrowserPanel::DeleteItems(const std::vector<std::filesystem::path>& items) {
		m_PendingDelete = items;   // may come from a shortcut, outside the ImGui frame
	}

	void ContentBrowserPanel::DrawDeleteDialog() {
		if (m_PendingDelete.empty()) return;
		const bool one = m_PendingDelete.size() == 1;
		constexpr UI::DialogButton buttons[] = { { "Delete", UI::DialogButton::Danger }, { "Cancel", UI::DialogButton::Plain } };
		const int pressed = UI::DrawMessageDialog("Delete assets", UI::Icon::Trash, UI::Colors::Danger().ToImU32(),
			one ? "Delete \"" + m_PendingDelete.front().filename().string() + "\"?" : "Delete " + std::to_string(m_PendingDelete.size()) + " items?",
			one ? "It goes to the recycle bin." : "They go to the recycle bin.", "What uses them will be left without them.", buttons);
		if (pressed < 0) return;
		const bool cancel = pressed == 1;

		const std::vector<std::filesystem::path> items = std::move(m_PendingDelete);
		m_PendingDelete.clear();
		if (cancel) return;
		StopSound();   // a streamed sound keeps its file open
		for (const auto& item : items) {
			if (!AssetFiles::Delete(item)) continue;
			m_Thumbnails.Forget(item);
			m_Waveforms.Forget(item);
		}
		m_Selection.Clear();
		m_Listing.Invalidate();
	}

	void ContentBrowserPanel::MoveDroppedItems(const std::filesystem::path& target, const std::string& pathList) {
		std::vector<std::filesystem::path> items;
		std::stringstream lines(pathList);
		for (std::string line; std::getline(lines, line);)
			if (!line.empty()) items.emplace_back(line);
		AssetFiles::MoveInto(target, items);
		m_Selection.Clear();
		m_Listing.Invalidate();
	}

	void ContentBrowserPanel::ImportInto(const std::filesystem::path& folder, const std::vector<std::string>& files) {
		const auto copied = AssetFiles::Import(files, folder);
		m_Listing.Invalidate();
		std::vector<std::filesystem::path> models;
		std::copy_if(copied.begin(), copied.end(), std::back_inserter(models), MeshImporter::IsSupported);
		if (!models.empty() && m_OnModelImport) m_OnModelImport(models);
	}

	void ContentBrowserPanel::OnEvent(Event& e) {
		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<FileDropEvent>([this](FileDropEvent& event) {
			if (!m_IsHovered) return false;
			const bool intoFolder = !m_HoveredFolder.empty() && std::filesystem::exists(m_HoveredFolder);
			ImportInto(intoFolder ? m_HoveredFolder : m_Navigator.Current(), event.GetPaths());
			return true;
		});
	}

	// ============================================================================
	// SHORTCUTS
	// ============================================================================

	void ContentBrowserPanel::SelectAll() {
		m_Selection.Clear();
		for (const auto& item : VisiblePaths()) m_Selection.Add(item);
	}

	void ContentBrowserPanel::DeleteSelectedItems() {
		DeleteItems(m_Selection.Paths());
	}

	void ContentBrowserPanel::DuplicateSelectedItem() {
		if (m_Selection.Count() == 1) AssetFiles::Duplicate(m_Selection.Paths().front());
		m_Listing.Invalidate();
	}

	void ContentBrowserPanel::RenameSelectedItem() {
		if (m_Selection.Count() == 1) BeginRename(m_Selection.Paths().front());
	}

	void ContentBrowserPanel::PasteItems() {
		m_Clipboard.PasteInto(m_Navigator.Current());
		m_Selection.Clear();
		m_Listing.Invalidate();
	}

}
