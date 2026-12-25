/**
 * @file ContentBrowserPanel.cpp
 * @brief Layout, menus and input of the asset browser
 */

#include "stpch.h"
#include "ContentBrowserPanel.h"
#include "UI/Controls/ValueSlider.h"
#include "Project/ProjectManager.h"
#include "AssetFileOperations.h"
#include "AssetFileTypes.h"

#include "Panels/BlueprintEditorPanel.h"
#include "Panels/Geometry/GeometryNodesPanel.h"
#include "Panels/AnimGraphPanel.h"
#include "Panels/BehaviorTreePanel.h"
#include "Panels/DataTablePanel.h"
#include "Panels/Sequencer/SequencerPanel.h"
#include "Panels/AudioEditorPanel.h"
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

		// Look of the browser's context menus
		struct ScopedMenuStyle {
			UI::ScopedColor Palette{ {
				{ImGuiCol_PopupBg, UI::Color(0.134f, 0.134f, 0.134f, 0.98f)},
				{ImGuiCol_Border, PanelColors::Border},
				{ImGuiCol_Header, UI::Color(0.167f, 0.167f, 0.167f, 1.0f)},
				{ImGuiCol_HeaderHovered, UI::Color(0.851f, 0.510f, 0.169f, 0.35f)},
				{ImGuiCol_HeaderActive, UI::Color(0.851f, 0.510f, 0.169f, 0.50f)},
				{ImGuiCol_Text, UI::Colors::TextPrimary()},
				{ImGuiCol_Separator, PanelColors::Border}
			} };
			UI::ScopedStyle Padding{ ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f) };
			UI::ScopedStyle Rounding{ ImGuiStyleVar_PopupRounding, 6.0f };
			UI::ScopedStyle Spacing{ ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f) };
			UI::ScopedStyle FramePadding{ ImGuiStyleVar_FramePadding, ImVec2(6.0f, 4.0f) };
		};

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
		m_NameDialog.Render();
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
			callbacks.onEmptySpaceRightClicked = [this]() { m_OpenCreateMenu = true; };
			callbacks.onItemPlay = [this](const std::filesystem::path& path) { ToggleSound(path); };

			// Space auditions the selected sound
			if (m_IsHovered && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) &&
				ImGui::IsKeyPressed(ImGuiKey_Space, false) && m_Selection.Count() == 1) {
				const std::filesystem::path selected = m_Selection.Paths().front();
				if (IsSound(selected) && !std::filesystem::is_directory(selected)) ToggleSound(selected);
			}

			m_HoveredFolder = m_FileGrid.Render(BuildFileGridItems(entries), m_Selection.Items(), callbacks).hoveredFolder;
			if (entries.empty()) {
				const char* message = m_SearchBuffer[0] ? "Nothing matches the search" : "Empty folder: drop files here or right-click to create";
				const ImVec2 size = ImGui::CalcTextSize(message);
				ImGui::SetCursorPos(ImVec2((ImGui::GetWindowWidth() - size.x) * 0.5f, ImGui::GetCursorPosY() + 40.0f));
				ImGui::TextDisabled("%s", message);
			}

			if (m_OpenCreateMenu) OpenPopup("FileGridContextMenu");
			if (m_OpenItemMenu) OpenPopup("ItemContextMenu");
			m_OpenCreateMenu = m_OpenItemMenu = false;
			{
				ScopedMenuStyle menuStyle;
				if (BeginPopup("FileGridContextMenu")) {
					RenderCreateMenu();
					EndPopup();
				}
				if (!m_MenuTarget.empty() && BeginPopup("ItemContextMenu")) {
					RenderItemMenu(m_MenuTarget);
					EndPopup();
				}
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

	void ContentBrowserPanel::RenderCreateMenu() {
		using namespace UI;
		const std::filesystem::path folder = m_Navigator.Current();
		// Each entry: its icon, then what it creates (shown at once)
		auto entry = [this](const char* label, Icon icon, Color color, const std::function<void()>& create) {
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const float side = ImGui::GetTextLineHeight();
			ImGui::SetCursorScreenPos(ImVec2(pos.x + side + 8.0f, pos.y));
			const bool clicked = MenuItem(label);
			DrawIcon(ImGui::GetWindowDrawList(), icon, pos, side, color.ToImU32());
			if (clicked) { create(); m_Listing.Invalidate(); }
		};
		SeparatorText("Create");
		entry("Folder", Icon::Folder, AssetFileTypes::FolderType().Color, [this, folder] {
			m_NameDialog.Open("Create New Folder", "Enter folder name:", "Create", "NewFolder",
				[this, folder](const std::string& name) { AssetFiles::CreateFolder(folder, name); m_Listing.Invalidate(); });
		});
		entry("Scene", Icon::AssetScene, AssetFileTypes::TypeOf("a.lunex").Color, [folder] { AssetFiles::CreateScene(folder); });
		entry("Script", Icon::AssetScript, AssetFileTypes::TypeOf("a.cpp").Color, [folder] { AssetFiles::CreateScript(folder); });
		entry("Material", Icon::AssetMaterial, AssetFileTypes::TypeOf("a.lumat").Color, [folder] { AssetFiles::CreateMaterial(folder); });
		entry("Blueprint", Icon::AssetBlueprint, AssetFileTypes::TypeOf("a.lublueprint").Color, [folder] {
			const auto path = AssetFiles::CreateBlueprint(folder);
			if (auto* editor = BlueprintEditorPanel::Get()) editor->Open(path);
		});
		entry("Geometry Nodes", Icon::EntityMesh, AssetFileTypes::TypeOf("a.lugeo").Color, [folder] {
			const auto path = AssetFiles::CreateGeometryNodes(folder);
			if (auto* editor = GeometryNodesPanel::Get()) editor->Open(path);
		});
		entry("Animation Graph", Icon::AssetBlueprint, AssetFileTypes::TypeOf("a.luanimgraph").Color, [folder] {
			const auto path = AnimGraphPanel::CreateIn(folder);
			if (!path.empty()) AnimGraphPanel::Open(path);
		});
		entry("Behavior Tree", Icon::AssetBlueprint, AssetFileTypes::TypeOf("a.lubehavior").Color, [folder] {
			const auto path = BehaviorTreePanel::CreateIn(folder);
			if (!path.empty()) BehaviorTreePanel::Open(path);
		});
		entry("Data Table", Icon::File, AssetFileTypes::TypeOf("a.ludata").Color, [folder] {
			const auto path = DataTablePanel::CreateIn(folder);
			if (!path.empty()) DataTablePanel::Open(path);
		});
		entry("Sequence", Icon::AssetAnimation, AssetFileTypes::TypeOf("a.lusequence").Color, [folder] {
			const auto path = SequencerPanel::CreateIn(folder);
			if (!path.empty()) SequencerPanel::Open(path);
		});
		entry("Audio Asset", Icon::AssetAudio, AssetFileTypes::TypeOf("a.luaudio").Color, [folder] {
			const auto path = AssetFiles::CreateAudioAsset(folder);
			if (auto* editor = AudioEditorPanel::Get()) editor->Open(path);
		});
		entry("Music", Icon::AssetAudio, AssetFileTypes::TypeOf("a.lumusic").Color, [folder] {
			const auto path = MusicEditorPanel::CreateIn(folder);
			if (!path.empty()) if (auto* editor = MusicEditorPanel::Get()) editor->Open(path);
		});
		Separator();
		if (MenuItem("Open in Explorer")) AssetFiles::ShowInExplorer(folder, false);
		if (MenuItem("Refresh")) RefreshAllThumbnails();
	}

	void ContentBrowserPanel::RenderItemMenu(const std::filesystem::path& path) {
		using namespace UI;
		const bool single = m_Selection.Count() <= 1;
		if (single) ImGui::Text("%s", path.filename().string().c_str());
		else ImGui::Text("%d items selected", static_cast<int>(m_Selection.Count()));
		Separator();

		const std::string ext = AssetFileTypes::Extension(path);
		if (single && ext == ".lumesh") {
			if (MenuItem("Create Prefab")) AssetFiles::CreatePrefabFromMesh(path, m_Navigator.Root() / "Prefabs");
			if (MenuItem("Reimport...") && m_OnMeshReimport) m_OnMeshReimport(path);
			Separator();
		}
		const std::vector<std::filesystem::path> models = single ? std::vector<std::filesystem::path>{ path } : m_Selection.Paths();
		if (std::all_of(models.begin(), models.end(), MeshImporter::IsSupported)) {
			if (MenuItem("Import as Mesh Asset...") && m_OnModelImport) m_OnModelImport(models);
			Separator();
		}
		if (std::all_of(models.begin(), models.end(), [](const auto& f) { return AudioAsset::IsAudioFile(AssetFileTypes::Extension(f)); })) {
			if (MenuItem(single ? "Create Audio Asset" : "Create Audio Asset with these sounds")) {
				const auto created = AudioEditorPanel::CreateFromFiles(models);
				m_Listing.Invalidate();
				if (!created.empty()) {
					m_Selection.Focus(created);
					if (auto* editor = AudioEditorPanel::Get()) editor->Open(created);
				}
			}
			Separator();
		}
		if (single && ext == ".lunex") {
			if (MenuItem("Set as start scene")) SetAsStartScene(path);
			Separator();
		}
		if (single && ext == ".lumat") {
			if (MenuItem("Open in Material Editor")) OpenAsset(path);
			Separator();
		}
		if (single && MenuItem("Rename")) BeginRename(path);
		if (MenuItem("Delete")) {
			DeleteItems(m_Selection.Paths());
			m_MenuTarget.clear();
		}
		if (single) {
			Separator();
			if (m_SearchBuffer[0] && MenuItem("Go to its folder")) {
				OpenFolder(path.parent_path());
				m_Selection.Focus(path);
			}
			if (MenuItem("Show in Explorer")) AssetFiles::ShowInExplorer(path, true);
			if (std::filesystem::is_directory(path) && MenuItem("Open in File Explorer")) AssetFiles::ShowInExplorer(path, false);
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
			AssetFiles::OpenWithSystem(path);   // scripts open in the code editor of the system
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
		m_NameDialog.Open("Rename Item", "Enter new name:", "Rename", path.filename().string(),
			[this, path](const std::string& name) {
				StopSound();   // a streamed sound keeps its file open
				const auto renamed = AssetFiles::Rename(path, name);
				m_Listing.Invalidate();
				if (renamed.empty()) return;
				m_Thumbnails.Forget(path);
				m_Waveforms.Forget(path);
				m_Selection.Clear();
			});
	}

	void ContentBrowserPanel::DeleteItems(const std::vector<std::filesystem::path>& items) {
		m_PendingDelete = items;   // may come from a shortcut, outside the ImGui frame
	}

	void ContentBrowserPanel::DrawDeleteDialog() {
		constexpr const char* kTitle = "Delete assets";
		if (m_PendingDelete.empty()) return;
		if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;

		if (m_PendingDelete.size() == 1) ImGui::Text("Move \"%s\" to the recycle bin?", m_PendingDelete.front().filename().string().c_str());
		else ImGui::Text("Move %zu items to the recycle bin?", m_PendingDelete.size());
		ImGui::Spacing();
		const bool confirm = ImGui::Button("Delete", ImVec2(110.0f, 0.0f));
		ImGui::SameLine();
		const bool cancel = ImGui::Button("Cancel", ImVec2(110.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape);
		if (confirm || cancel) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		if (!confirm && !cancel) return;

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

	void ContentBrowserPanel::OnEvent(Event& e) {
		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<FileDropEvent>([this](FileDropEvent& event) {
			if (!m_IsHovered) return false;
			const bool intoFolder = !m_HoveredFolder.empty() && std::filesystem::exists(m_HoveredFolder);
			const auto copied = AssetFiles::Import(event.GetPaths(), intoFolder ? m_HoveredFolder : m_Navigator.Current());
			m_Listing.Invalidate();
			std::vector<std::filesystem::path> models;
			std::copy_if(copied.begin(), copied.end(), std::back_inserter(models), MeshImporter::IsSupported);
			if (!models.empty() && m_OnModelImport) m_OnModelImport(models);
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
