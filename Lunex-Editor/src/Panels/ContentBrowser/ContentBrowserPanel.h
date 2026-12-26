#pragma once

/**
 * @file ContentBrowserPanel.h
 * @brief The asset browser: folder tree, file grid, context menus and dialogs. It draws and
 * wires the pieces of Panels/ContentBrowser:
 *   DirectoryNavigator     current folder and back / forward history
 *   DirectoryListing       entries of the folder, sorted, with sizes
 *   AssetSelection         selected files and the click rules
 *   AssetThumbnailProvider thumbnails (the rest show the icon of their type, AssetFileTypes)
 *   AssetClipboard         copy / cut / paste
 *   AssetFiles             every change to the files on disk
 *   NameDialog             new folder and rename
 */

#include "ContentBrowserPayload.h"
#include "AssetClipboard.h"
#include "AssetSelection.h"
#include "AssetThumbnailProvider.h"
#include "AudioWaveformLoader.h"
#include "DirectoryListing.h"
#include "DirectoryNavigator.h"
#include "UI/LunexUI.h"
#include "Audio/AudioEngine.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

namespace Lunex {

	class Event;

	// How the browser looks, saved with the project (EditorSettings)
	struct ContentBrowserPreferences {
		UI::FileGridView View = UI::FileGridView::Grid;
		float ThumbnailSize = 96.0f;
		float SidebarWidth = 200.0f;
	};

	class ContentBrowserPanel {
	public:
		using OpenFn = std::function<void(const std::filesystem::path&)>;
		using ImportFn = std::function<void(const std::vector<std::filesystem::path>&)>;

		ContentBrowserPanel();

		// While a project loads: nothing is read or rendered for the pictures of the files
		void PauseThumbnails(bool pause) { m_PauseThumbnails = pause; }
		void OnImGuiRender();
		void OnEvent(Event& e);
		void SetRootDirectory(const std::filesystem::path& directory);
		// Opens the file's folder and selects it
		void Reveal(const std::filesystem::path& file) {
			m_Navigator.Open(file.parent_path());
			m_Selection.Clear();
			m_Selection.Add(file);
		}
		void OpenAsset(const std::filesystem::path& path);   // in the editor of its kind
		const std::filesystem::path& GetCurrentDirectory() const { return m_Navigator.Current(); }
		ContentBrowserPreferences& GetPreferences() { return m_Preferences; }

		void SetOnAnimationOpenCallback(const OpenFn& callback) { m_OnAnimationOpen = callback; }
		void SetOnMaterialOpenCallback(const OpenFn& callback) { m_OnMaterialOpen = callback; }
		void SetOnSceneOpenCallback(const OpenFn& callback) { m_OnSceneOpen = callback; }
		// Model files (.fbx, .gltf...) and mesh assets go through the import dialog
		void SetOnModelImportCallback(const ImportFn& callback) { m_OnModelImport = callback; }
		void SetOnMeshReimportCallback(const OpenFn& callback) { m_OnMeshReimport = callback; }

		// Thumbnails
		Ref<Texture2D> GetThumbnail(const std::filesystem::path& path) { return m_Thumbnails.Get(path); }   // null while it is not ready
		void InvalidateMaterialThumbnail(const std::filesystem::path& materialPath) { m_Thumbnails.InvalidateMaterial(materialPath); }
		void InvalidateThumbnailDiskCache(const std::filesystem::path& materialPath) { m_Thumbnails.InvalidateMaterialDiskCache(materialPath); }
		void RefreshAllThumbnails();

		// Editor shortcuts
		void SelectAll();
		void ClearSelection() { m_Selection.Clear(); }
		bool HasSelection() const { return !m_Selection.Empty(); }
		void DeleteSelectedItems();
		void DuplicateSelectedItem();
		void RenameSelectedItem();
		void CopySelectedItems() { m_Clipboard.Copy(m_Selection.Paths()); }
		void CutSelectedItems() { m_Clipboard.Cut(m_Selection.Paths()); }
		void PasteItems();
		void NavigateBack() { if (m_Navigator.Back()) m_Selection.Clear(); }
		void NavigateForward() { if (m_Navigator.Forward()) m_Selection.Clear(); }
		void NavigateUp() { if (m_Navigator.Up()) m_Selection.Clear(); }

	private:
		void RenderTopBar();
		void RenderSidebar();
		void RenderFileGrid();
		void RenderBottomBar();
		void RenderFolderMenu();
		void RenderCreatePicker();
		void Create(size_t kind);   // of the kinds of the picker, named in place
		void ImportFiles();
		void ImportInto(const std::filesystem::path& folder, const std::vector<std::string>& files);
		void RenderItemMenu(const std::filesystem::path& path);

		// Entries of the current folder that pass the search, in the order shown
		std::vector<DirectoryEntry> VisibleEntries();
		std::vector<std::filesystem::path> VisiblePaths();
		std::vector<UI::FileGridItem> BuildFileGridItems(const std::vector<DirectoryEntry>& entries);

		void OpenFolder(const std::filesystem::path& directory);
		void BeginRename(const std::filesystem::path& path);
		void EndRename(const std::filesystem::path& path, const std::optional<std::string>& name);
		void SetAsStartScene(const std::filesystem::path& path);
		// Asks once, then moves them to the recycle bin
		void DeleteItems(const std::vector<std::filesystem::path>& items);
		void DrawDeleteDialog();
		void MoveDroppedItems(const std::filesystem::path& target, const std::string& pathList);
		// The play button of a sound: stops it when it is the one sounding, else plays it
		void ToggleSound(const std::filesystem::path& path);
		void StopSound();

		DirectoryNavigator m_Navigator;
		DirectoryListing m_Listing;
		AssetSelection m_Selection;
		AssetThumbnailProvider m_Thumbnails;
		AudioWaveformLoader m_Waveforms;
		AudioVoice m_Sounding = 0;
		std::filesystem::path m_SoundingPath;
		bool m_PauseThumbnails = false;
		AssetClipboard m_Clipboard;
		std::filesystem::path m_Created;        // waiting for its first name
		bool m_OpenCreated = false;             // in its editor, once it has it
		std::vector<std::filesystem::path> m_PendingDelete;   // waiting for the confirmation

		OpenFn m_OnMaterialOpen;
		OpenFn m_OnAnimationOpen;
		OpenFn m_OnSceneOpen;
		ImportFn m_OnModelImport;
		OpenFn m_OnMeshReimport;

		char m_SearchBuffer[256] = "";
		std::filesystem::path m_MenuTarget;   // item of the open item menu
		bool m_OpenItemMenu = false;
		bool m_OpenFolderMenu = false;
		bool m_OpenCreatePicker = false;

		// OS file drops land in the hovered folder card, else in the current folder
		bool m_IsHovered = false;
		bool m_WasFocused = false;
		std::filesystem::path m_HoveredFolder;

		ContentBrowserPreferences m_Preferences;
		size_t m_VisibleCount = 0;
		static constexpr float MinSidebarWidth = 150.0f;
		static constexpr float MaxSidebarWidth = 400.0f;

		UI::FileGrid m_FileGrid;
		UI::DirectoryTree m_DirectoryTree;
		UI::NavigationBar m_NavigationBar;
	};

}
