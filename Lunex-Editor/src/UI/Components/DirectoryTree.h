/**
 * @file DirectoryTree.h
 * @brief Directory Tree Component for Content Browser Sidebar
 */

#pragma once

#include "../UICore.h"
#include <filesystem>
#include <functional>

namespace Lunex::UI {

	// ============================================================================
	// DIRECTORY TREE COMPONENT
	// ============================================================================
	
	struct DirectoryTreeStyle {
		float indentSpacing = 12.0f;
		float itemSpacing = 2.0f;
		float iconSize = 15.0f;
		float arrowWidth = 20.0f;
		Color headerColor = Color(0.144f, 0.144f, 0.144f, 0.0f);
		Color hoverColor = Colors::BgHover();
		Color selectedColor = Colors::Selected();
		Color textColor = Colors::TextPrimary();
		Color labelColor = Colors::TextMuted();
		Color folderColor = Color(0.86f, 0.66f, 0.30f, 1.0f);
	};
	
	struct DirectoryTreeCallbacks {
		std::function<void(const std::filesystem::path&)> onDirectorySelected;
		std::function<void(const std::filesystem::path&, const std::string&)> onFilesDropped;  // target, payload
		std::function<void(const std::filesystem::path&, const void*, size_t)> onSingleItemDropped;
		// The folders inside a folder: calls `add` for each (its path, whether it has folders inside)
		std::function<void(const std::filesystem::path&, const std::function<void(const std::filesystem::path&, bool)>&)> listFolders;
	};
	
	/**
	 * @class DirectoryTree
	 * @brief Renders a hierarchical directory tree with drag-drop support
	 * 
	 * Features:
	 * - Recursive directory display (folders given by the caller: it never reads the disk)
	 * - Vector folder icons (open on the current folder)
	 * - Selection highlighting
	 * - Drag & drop targets
	 */
	class DirectoryTree {
	public:
		DirectoryTree() = default;
		~DirectoryTree() = default;
		
		/**
		 * @brief Render the directory tree
		 * @param rootPath Root directory path
		 * @param rootLabel Label for root node (e.g., "Assets")
		 * @param currentDirectory Currently selected directory
		 * @param callbacks Event callbacks
		 */
		void Render(const std::filesystem::path& rootPath,
					const std::string& rootLabel,
					const std::filesystem::path& currentDirectory,
					const DirectoryTreeCallbacks& callbacks);
		
		// Style configuration
		void SetStyle(const DirectoryTreeStyle& style) { m_Style = style; }
		DirectoryTreeStyle& GetStyle() { return m_Style; }
		const DirectoryTreeStyle& GetStyle() const { return m_Style; }
		
	private:
		DirectoryTreeStyle m_Style;
		
		void RenderDirectoryNode(const std::filesystem::path& path,
								 bool hasSubdirs,
								 const std::filesystem::path& currentDirectory,
								 const DirectoryTreeCallbacks& callbacks);
		void RenderChildren(const std::filesystem::path& path,
							const std::filesystem::path& currentDirectory,
							const DirectoryTreeCallbacks& callbacks);
		
		void RenderFolderIcon(ImVec2 cursorPos, bool open);
		void HandleDragDropTarget(const std::filesystem::path& targetPath,
								  const DirectoryTreeCallbacks& callbacks);
	};
	
} // namespace Lunex::UI
