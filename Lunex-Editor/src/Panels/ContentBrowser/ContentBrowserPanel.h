#pragma once

/**
 * @file ContentBrowserPanel.h
 * @brief The asset browser: folder tree, file grid, context menus and dialogs. It draws and
 * wires the pieces of Panels/ContentBrowser:
 *   DirectoryNavigator     current folder and back / forward history
 *   AssetSelection         selected files and the click rules
 *   AssetThumbnailProvider icons and thumbnails
 *   AssetClipboard         copy / cut / paste
 *   AssetFiles             every change to the files on disk
 *   NameDialog             new folder and rename
 */

#include "ContentBrowserPayload.h"
#include "AssetClipboard.h"
#include "AssetSelection.h"
#include "AssetThumbnailProvider.h"
#include "DirectoryNavigator.h"
#include "NameDialog.h"
#include "UI/LunexUI.h"

#include <filesystem>
#include <functional>
#include <vector>

namespace Lunex {

	class Event;

	class ContentBrowserPanel {
	public:
		using OpenFn = std::function<void(const std::filesystem::path&)>;

		ContentBrowserPanel();

		void OnImGuiRender();
		void OnEvent(Event& e);
		void SetRootDirectory(const std::filesystem::path& directory);
		const std::filesystem::path& GetCurrentDirectory() const { return m_Navigator.Current(); }

		void SetOnAnimationOpenCallback(const OpenFn& callback) { m_OnAnimationOpen = callback; }
		void SetOnMaterialOpenCallback(const OpenFn& callback) { m_OnMaterialOpen = callback; }

		// Thumbnails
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
		void RenderCreateMenu();
		void RenderItemMenu(const std::filesystem::path& path);

		// Items of the current folder that pass the search, in the order shown
		std::vector<std::filesystem::path> VisibleItems() const;
		std::vector<UI::FileGridItem> BuildFileGridItems(const std::vector<std::filesystem::path>& paths);

		void OpenFolder(const std::filesystem::path& directory);
		void OpenAsset(const std::filesystem::path& path);
		void BeginRename(const std::filesystem::path& path);
		void DeleteItems(const std::vector<std::filesystem::path>& items);
		void MoveDroppedItems(const std::filesystem::path& target, const std::string& pathList);

		DirectoryNavigator m_Navigator;
		AssetSelection m_Selection;
		AssetThumbnailProvider m_Thumbnails;
		AssetClipboard m_Clipboard;
		NameDialog m_NameDialog;

		OpenFn m_OnMaterialOpen;
		OpenFn m_OnAnimationOpen;

		char m_SearchBuffer[256] = "";
		std::filesystem::path m_MenuTarget;   // item of the open item menu
		bool m_OpenItemMenu = false;
		bool m_OpenCreateMenu = false;

		// OS file drops land in the hovered folder card, else in the current folder
		bool m_IsHovered = false;
		bool m_WasFocused = false;
		std::filesystem::path m_HoveredFolder;

		float m_ThumbnailSize = 96.0f;
		float m_SidebarWidth = 200.0f;
		static constexpr float MinSidebarWidth = 150.0f;
		static constexpr float MaxSidebarWidth = 400.0f;

		UI::FileGrid m_FileGrid;
		UI::DirectoryTree m_DirectoryTree;
		UI::NavigationBar m_NavigationBar;
	};

}
