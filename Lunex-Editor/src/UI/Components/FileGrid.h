/**
 * @file FileGrid.h
 * @brief Files and folders of one directory, as cards or as a list (content browser).
 *
 * Items come ready to draw: name, type label, icon and color of the type, and a picture when
 * there is one (image, rendered material or mesh). Without a picture the card shows the
 * vector icon of the type. Sounds show their waveform and a play button. Selection (click, Ctrl, Shift, rectangle) and drag and drop work
 * the same in both views.
 */

#pragma once

#include "../UICore.h"
#include "../Icons/Icons.h"
#include "Renderer/Texture.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

namespace Lunex::UI {

	enum class FileGridView { Grid, List };

	struct FileGridStyle {
		FileGridView view = FileGridView::Grid;
		float thumbnailSize = 96.0f;   // grid cell width
		float padding = 12.0f;
		float rowHeight = 24.0f;       // list
		float cardRounding = 5.0f;
		float cardPadding = 6.0f;
		Color cardBgColor = Color(0.165f, 0.165f, 0.165f, 1.0f);
		Color pictureBgColor = Color(0.105f, 0.105f, 0.105f, 1.0f);
		Color textColor = Colors::TextPrimary();
		Color mutedColor = Colors::TextMuted();
		Color hoverColor = Color(1.0f, 1.0f, 1.0f, 0.06f);
		Color selectedBorderColor = Colors::SelectedBorder();
		Color selectedFillColor = Colors::Selected();
		Color stripeColor = Color(1.0f, 1.0f, 1.0f, 0.018f);   // every other list row
		Color selectionRectFill = Color(0.05f, 0.65f, 0.77f, 0.12f);
		Color selectionRectBorder = Color(0.05f, 0.65f, 0.77f, 0.55f);
		Color dropTargetColor = Colors::Primary();
		Color playHoverColor = Colors::Primary();
	};

	struct FileGridItem {
		std::filesystem::path path;
		std::string name;
		std::string typeLabel;
		Icon icon = Icon::File;     // folders: the emblem of what they hold (Icon::Folder = none)
		Color typeColor = Color(0.5f, 0.5f, 0.55f, 1.0f);
		Ref<Texture2D> thumbnail;   // null: the icon
		std::string detail;         // list: size, item count...
		bool isDirectory = false;
		bool hasContents = false;   // folders: not empty
		bool isWide = false;        // panoramas (HDRI): two cells
		bool isSound = false;       // has a play button
		std::shared_ptr<const std::vector<glm::vec2>> waveform;   // min / max per column, -1..1
		float playing = -1.0f;      // 0..1 while it sounds, < 0 when it does not
	};

	struct FileGridResult {
		std::filesystem::path hoveredFolder;   // OS file drops land here
		bool isSelecting = false;
	};

	struct FileGridCallbacks {
		std::function<void(const std::filesystem::path&)> onItemClicked;
		std::function<void(const std::filesystem::path&)> onItemDoubleClicked;
		std::function<void(const std::filesystem::path&)> onItemRightClicked;
		std::function<void(const std::filesystem::path&, const void*, size_t)> onItemDropped;
		std::function<void(const std::filesystem::path&, const std::string&)> onMultiItemDropped;
		std::function<void()> onEmptySpaceClicked;
		std::function<void()> onEmptySpaceRightClicked;
		std::function<void(const std::filesystem::path&)> onItemPlay;
		// The end of a rename in place. Without a name it was left as it was
		std::function<void(const std::filesystem::path&, const std::optional<std::string>&)> onItemNamed;
	};

	class FileGrid {
	public:
		FileGridResult Render(const std::vector<FileGridItem>& items, std::set<std::string>& selectedItems,
			const FileGridCallbacks& callbacks);

		// The name of the item becomes a text field, as soon as it is among the items: Enter or a click elsewhere
		// takes it, Escape leaves it
		void BeginRename(const std::filesystem::path& path, const std::string& name);
		bool IsRenaming() const { return !m_Renamed.empty(); }

		FileGridStyle& GetStyle() { return m_Style; }
		const FileGridStyle& GetStyle() const { return m_Style; }

	private:
		// Screen rectangle of every item, in order
		std::vector<ImRect> Layout(const std::vector<FileGridItem>& items) const;

		void DrawCard(ImDrawList& dl, const FileGridItem& item, const ImRect& rect) const;
		void DrawFolderCard(ImDrawList& dl, const FileGridItem& item, const ImRect& rect, bool open) const;
		void DrawRow(ImDrawList& dl, const FileGridItem& item, const ImRect& rect, size_t index) const;
		void DrawPicture(ImDrawList& dl, const FileGridItem& item, ImVec2 min, ImVec2 max) const;
		void DrawWaveform(ImDrawList& dl, const FileGridItem& item, ImVec2 min, ImVec2 max) const;
		ImRect PlayButtonRect(const ImRect& item) const;
		void DrawPlayButton(ImDrawList& dl, const FileGridItem& item, const ImRect& button, bool hovered) const;
		// The field over the name of the item. True when it ended
		bool RenameField(const FileGridItem& item, const ImRect& rect, std::optional<std::string>& name);
		void DrawState(ImDrawList& dl, const ImRect& rect, bool selected, bool hovered, bool dropTarget) const;

		void UpdateSelectionRectangle(std::set<std::string>& selectedItems);
		void DragSource(const FileGridItem& item, const std::set<std::string>& selectedItems) const;
		void DropTarget(const FileGridItem& item, const FileGridCallbacks& callbacks) const;
		ImRect SelectionRectangle() const;

		FileGridStyle m_Style;
		std::filesystem::path m_Renamed;   // empty: none
		char m_Name[200] = {};
		int m_RenameFrames = 0;            // since it began
		bool m_IsSelecting = false;
		ImVec2 m_SelectionStart, m_SelectionEnd;
	};

} // namespace Lunex::UI
