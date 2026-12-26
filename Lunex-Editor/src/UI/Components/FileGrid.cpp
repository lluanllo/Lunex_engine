/**
 * @file FileGrid.cpp
 * @brief Cards and list rows of the content browser
 */

#include "stpch.h"
#include "FileGrid.h"
#include "../Controls/UIText.h"
#include "../Icons/FolderIcon.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"

#include <algorithm>

namespace Lunex::UI {

	namespace {
		constexpr float kNameHeight = 18.0f;    // one line of text under the picture
		constexpr float kLabelHeight = 15.0f;   // type label
		constexpr float kPlaySize = 22.0f;      // play button of a card

		ImU32 U32(const Color& c) { return c.ToImU32(); }
		Color Alpha(Color c, float a) { c.a = a; return c; }

		ImTextureID TextureId(const Ref<Texture2D>& texture) { return (ImTextureID)(intptr_t)texture->GetRendererID(); }

		void CenteredText(ImDrawList& dl, float left, float width, float y, ImU32 color, const std::string& text) {
			const float textWidth = ImGui::CalcTextSize(text.c_str()).x;
			dl.AddText(ImVec2(left + (width - textWidth) * 0.5f, y), color, text.c_str());
		}
	}

	// ============================================================================
	// FRAME
	// ============================================================================

	FileGridResult FileGrid::Render(const std::vector<FileGridItem>& items, std::set<std::string>& selectedItems,
		const FileGridCallbacks& callbacks) {
		FileGridResult result;
		const ImGuiIO& io = ImGui::GetIO();
		const bool windowHovered = ImGui::IsWindowHovered();

		// Empty space: rectangle selection, context menu
		if (windowHovered && !ImGui::IsAnyItemHovered()) {
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyCtrl && !io.KeyShift) {
				m_IsSelecting = true;
				m_SelectionStart = m_SelectionEnd = ImGui::GetMousePos();
				selectedItems.clear();
				if (callbacks.onEmptySpaceClicked) callbacks.onEmptySpaceClicked();
			}
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && callbacks.onEmptySpaceRightClicked) callbacks.onEmptySpaceRightClicked();
		}

		const std::vector<ImRect> rects = Layout(items);
		ImDrawList& dl = *ImGui::GetWindowDrawList();
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		float bottom = origin.y;
		std::optional<std::string> newName;
		bool named = false, found = false;

		for (size_t i = 0; i < items.size(); i++) {
			const FileGridItem& item = items[i];
			const ImRect& rect = rects[i];
			const std::string key = item.path.string();
			bottom = std::max(bottom, rect.Max.y);

			ImGui::SetCursorScreenPos(rect.Min);
			if (IsRenaming() && item.path == m_Renamed) {   // only a name for now
				found = true;
				FileGridItem unnamed = item;
				unnamed.name.clear();
				if (m_Style.view == FileGridView::List) DrawRow(dl, unnamed, rect, i);
				else if (item.isDirectory) DrawFolderCard(dl, unnamed, rect, false);
				else DrawCard(dl, unnamed, rect);
				DrawState(dl, rect, true, false, false);
				named = RenameField(item, rect, newName);
				continue;
			}
			ImGui::PushID(key.c_str());
			ImGui::InvisibleButton("##item", rect.GetSize());
			const bool hovered = ImGui::IsItemHovered();
			const bool dropTarget = item.isDirectory && ImGui::IsDragDropActive() &&
				ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

			if (m_IsSelecting && SelectionRectangle().Overlaps(rect)) selectedItems.insert(key);
			const bool selected = selectedItems.count(key) > 0;

			if (m_Style.view == FileGridView::List) DrawRow(dl, item, rect, i);
			else if (item.isDirectory) DrawFolderCard(dl, item, rect, hovered || dropTarget);
			else DrawCard(dl, item, rect);
			DrawState(dl, rect, selected, hovered, dropTarget);

			// The play button is part of the item's InvisibleButton: a press on it is not a press on the item
			bool onPlay = false, pressedPlay = false;
			if (item.isSound && (hovered || item.playing >= 0.0f || ImGui::IsItemActive())) {
				const ImRect button = PlayButtonRect(rect);
				onPlay = hovered && ImGui::IsMouseHoveringRect(button.Min, button.Max);
				pressedPlay = (onPlay && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ||
					(ImGui::IsItemActive() && button.Contains(ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left]));
				DrawPlayButton(dl, item, button, onPlay);
			}

			if (item.isDirectory && hovered) result.hoveredFolder = item.path;
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
				m_IsSelecting = false;
				if (onPlay) { if (callbacks.onItemPlay) callbacks.onItemPlay(item.path); }
				else if (callbacks.onItemClicked) callbacks.onItemClicked(item.path);
			}
			if (hovered && !onPlay && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && callbacks.onItemDoubleClicked)
				callbacks.onItemDoubleClicked(item.path);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && callbacks.onItemRightClicked)
				callbacks.onItemRightClicked(item.path);
			if (hovered && !onPlay && !ImGui::IsDragDropActive() && !item.detail.empty() && m_Style.view == FileGridView::Grid) {
				// Below the card: at the mouse it would cover the play button
				ImGui::SetNextWindowPos(ImVec2(rect.Min.x, rect.Max.y + 4.0f));
				ImGui::SetItemTooltip("%s\n%s  %s", item.name.c_str(), item.typeLabel.c_str(), item.detail.c_str());
			}

			if (!pressedPlay) DragSource(item, selectedItems);
			if (item.isDirectory) DropTarget(item, callbacks);
			ImGui::PopID();
		}

		// Room for the scrollbar
		ImGui::SetCursorScreenPos(ImVec2(origin.x, bottom + m_Style.padding));
		ImGui::Dummy(ImVec2(0.0f, 0.0f));

		// (a file just created may take a moment to be listed; one that never is, was left)
		if (IsRenaming() && !found && ++m_RenameFrames > 120) named = true;
		if (named) {
			const std::filesystem::path path = std::move(m_Renamed);
			m_Renamed.clear();
			if (callbacks.onItemNamed) callbacks.onItemNamed(path, newName);
		}

		UpdateSelectionRectangle(selectedItems);
		result.isSelecting = m_IsSelecting;
		return result;
	}

	void FileGrid::BeginRename(const std::filesystem::path& path, const std::string& name) {
		m_Renamed = path;
		m_RenameFrames = 0;
		strncpy_s(m_Name, name.c_str(), _TRUNCATE);
	}

	bool FileGrid::RenameField(const FileGridItem& item, const ImRect& rect, std::optional<std::string>& name) {
		const float height = ImGui::GetTextLineHeight() + 4.0f;
		ImVec2 at;
		float width;
		if (m_Style.view == FileGridView::List) {
			at = ImVec2(rect.Min.x + rect.GetHeight() + 4.0f, rect.Min.y + (rect.GetHeight() - height) * 0.5f);
			width = rect.Min.x + rect.GetWidth() * 0.56f - at.x;
		}
		else {
			at = ImVec2(rect.Min.x + 3.0f, rect.Min.y + m_Style.thumbnailSize - (item.isDirectory ? 1.0f : 4.0f));
			width = rect.GetWidth() - 6.0f;
		}
		// Into view first: a field that is not seen cannot be written in. And after the menu that asked for it closed
		m_RenameFrames++;
		if (m_RenameFrames == 1) {
			ImGui::Dummy(rect.GetSize());
			ImGui::SetScrollHereY();
			return false;
		}
		ImGui::SetCursorScreenPos(at);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f, 2.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
		ImGui::PushStyleColor(ImGuiCol_Border, U32(m_Style.selectedBorderColor));
		ImGui::PushStyleColor(ImGuiCol_FrameBg, U32(m_Style.pictureBgColor));
		ImGui::SetNextItemWidth(width);
		if (m_RenameFrames == 3) ImGui::SetKeyboardFocusHere();
		const bool enter = ImGui::InputText("##Rename", m_Name, sizeof(m_Name), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
		const bool left = ImGui::IsItemDeactivated();
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar(2);
		if (!enter && !left && m_RenameFrames < 10) return false;   // the focus takes a frame
		if (!enter && !left && ImGui::IsItemActive()) return false;
		if (!ImGui::IsKeyPressed(ImGuiKey_Escape, false)) name = m_Name;
		return true;
	}

	std::vector<ImRect> FileGrid::Layout(const std::vector<FileGridItem>& items) const {
		std::vector<ImRect> rects;
		rects.reserve(items.size());
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x;

		if (m_Style.view == FileGridView::List) {
			for (size_t i = 0; i < items.size(); i++) {
				const float y = origin.y + i * m_Style.rowHeight;
				rects.emplace_back(ImVec2(origin.x, y), ImVec2(origin.x + width, y + m_Style.rowHeight));
			}
			return rects;
		}

		const float cell = m_Style.thumbnailSize + m_Style.padding;
		const int columns = std::max(2, static_cast<int>((width + m_Style.padding) / cell));   // a panorama needs two
		const float cardHeight = m_Style.thumbnailSize + kNameHeight + kLabelHeight + m_Style.cardPadding;
		int column = 0;
		float y = origin.y;
		for (const FileGridItem& item : items) {
			const int span = item.isWide ? 2 : 1;
			if (column + span > columns) { column = 0; y += cardHeight + m_Style.padding; }
			const float x = origin.x + column * cell;
			rects.emplace_back(ImVec2(x, y), ImVec2(x + cell * span - m_Style.padding, y + cardHeight));
			column += span;
		}
		return rects;
	}

	// ============================================================================
	// DRAWING
	// ============================================================================

	void FileGrid::DrawPicture(ImDrawList& dl, const FileGridItem& item, ImVec2 min, ImVec2 max) const {
		const float rounding = m_Style.cardRounding - 1.0f;
		if (item.thumbnail && item.thumbnail->GetRendererID()) {
			dl.AddRectFilled(min, max, U32(m_Style.pictureBgColor), rounding);
			dl.AddImageRounded(TextureId(item.thumbnail), min, max, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, rounding);
			return;
		}
		if (item.waveform && !item.waveform->empty()) {
			DrawWaveform(dl, item, min, max);
			return;
		}
		// No picture: the icon of the type on a tint of its color
		dl.AddRectFilled(min, max, U32(m_Style.pictureBgColor), rounding);
		dl.AddRectFilled(min, max, U32(Alpha(item.typeColor, 0.08f)), rounding);
		const float side = std::min(max.x - min.x, max.y - min.y) * 0.46f;
		const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
		DrawIcon(&dl, item.icon, ImVec2(center.x - side * 0.5f, center.y - side * 0.5f), side, U32(Alpha(item.typeColor, 0.9f)));
	}

	void FileGrid::DrawWaveform(ImDrawList& dl, const FileGridItem& item, ImVec2 min, ImVec2 max) const {
		dl.AddRectFilled(min, max, U32(m_Style.pictureBgColor), m_Style.cardRounding - 1.0f);
		const std::vector<glm::vec2>& columns = *item.waveform;
		const float left = min.x + 4.0f, width = max.x - min.x - 8.0f;
		const float mid = (min.y + max.y) * 0.5f, half = (max.y - min.y) * 0.42f;
		// A bar every 3 pixels, each one the loudest of the columns it stands for
		const size_t bars = std::min(columns.size(), static_cast<size_t>(std::max(width / 3.0f, 1.0f)));
		const float step = width / bars;
		for (size_t i = 0; i < bars; i++) {
			float level = 0.0f;
			for (size_t c = i * columns.size() / bars; c < (i + 1) * columns.size() / bars; c++)
				level = std::max({ level, -columns[c].x, columns[c].y });
			const float height = std::max(level * half, 0.5f);
			const bool played = item.playing >= 0.0f && (i + 0.5f) / bars <= item.playing;
			const float alpha = item.playing < 0.0f ? 0.75f : played ? 1.0f : 0.35f;
			const float x = left + i * step;
			dl.AddRectFilled(ImVec2(x, mid - height), ImVec2(x + std::max(step - 1.0f, 1.0f), mid + height), U32(Alpha(item.typeColor, alpha)));
		}
	}

	ImRect FileGrid::PlayButtonRect(const ImRect& item) const {
		// List: over the icon
		if (m_Style.view == FileGridView::List) {
			const float side = item.GetHeight() - 4.0f;
			const ImVec2 min(item.Min.x + 6.0f, item.Min.y + 2.0f);
			return ImRect(min, ImVec2(min.x + side, min.y + side));
		}
		// Card: lower right corner of the picture
		const ImVec2 max(item.Max.x - m_Style.cardPadding - 3.0f, item.Min.y + m_Style.thumbnailSize - m_Style.cardPadding - 3.0f);
		return ImRect(ImVec2(max.x - kPlaySize, max.y - kPlaySize), max);
	}

	void FileGrid::DrawPlayButton(ImDrawList& dl, const FileGridItem& item, const ImRect& button, bool hovered) const {
		const ImVec2 center = button.GetCenter();
		const float radius = button.GetWidth() * 0.5f;
		dl.AddCircleFilled(center, radius, U32(hovered ? m_Style.playHoverColor : Alpha(m_Style.pictureBgColor, 0.92f)));
		dl.AddCircle(center, radius, U32(Alpha(item.typeColor, 0.8f)));
		const float side = radius;
		DrawIcon(&dl, item.playing >= 0.0f ? Icon::Stop : Icon::Play, ImVec2(center.x - side * 0.5f, center.y - side * 0.5f), side, U32(m_Style.textColor));
	}

	void FileGrid::DrawCard(ImDrawList& dl, const FileGridItem& item, const ImRect& rect) const {
		const float pad = m_Style.cardPadding;
		dl.AddRectFilled(ImVec2(rect.Min.x + 2, rect.Min.y + 3), ImVec2(rect.Max.x + 2, rect.Max.y + 3), IM_COL32(0, 0, 0, 70), m_Style.cardRounding);
		dl.AddRectFilled(rect.Min, rect.Max, U32(m_Style.cardBgColor), m_Style.cardRounding);

		const ImVec2 pictureMin(rect.Min.x + pad, rect.Min.y + pad);
		const ImVec2 pictureMax(rect.Max.x - pad, rect.Min.y + m_Style.thumbnailSize - pad);
		DrawPicture(dl, item, pictureMin, pictureMax);

		// Type stripe along the bottom edge
		dl.AddRectFilled(ImVec2(rect.Min.x, rect.Max.y - 2.5f), rect.Max, U32(item.typeColor), m_Style.cardRounding, ImDrawFlags_RoundCornersBottom);

		const float textWidth = rect.GetWidth() - pad * 2.0f;
		const float nameY = pictureMax.y + 4.0f;
		CenteredText(dl, rect.Min.x + pad, textWidth, nameY, U32(m_Style.textColor), FitText(item.name, textWidth));
		CenteredText(dl, rect.Min.x + pad, textWidth, nameY + kNameHeight - 2.0f, U32(Alpha(item.typeColor, 0.8f)), item.typeLabel);
	}

	namespace {
		FolderIconStyle FolderStyle(const FileGridItem& item, bool open) {
			FolderIconStyle style;
			style.Color = U32(item.typeColor);
			style.Emblem = item.icon;
			style.HasContents = item.hasContents;
			style.Open = open;
			return style;
		}
	}

	void FileGrid::DrawFolderCard(ImDrawList& dl, const FileGridItem& item, const ImRect& rect, bool open) const {
		// A faint plate in the folder's color (stronger when it opens), then the folder
		dl.AddRectFilled(rect.Min, rect.Max, U32(Alpha(item.typeColor, open ? 0.10f : 0.035f)), m_Style.cardRounding);
		const float side = m_Style.thumbnailSize * 0.82f;
		const float top = rect.Min.y + (m_Style.thumbnailSize - side) * 0.5f;
		DrawFolderIcon(&dl, ImVec2(rect.Min.x + (rect.GetWidth() - side) * 0.5f, top), side, FolderStyle(item, open));
		const float nameY = rect.Min.y + m_Style.thumbnailSize + 2.0f;
		CenteredText(dl, rect.Min.x, rect.GetWidth(), nameY, U32(m_Style.textColor), FitText(item.name, rect.GetWidth() - 4.0f));
		if (!item.detail.empty())
			CenteredText(dl, rect.Min.x, rect.GetWidth(), nameY + kNameHeight - 2.0f, U32(m_Style.mutedColor), FitText(item.detail, rect.GetWidth() - 4.0f));
	}

	void FileGrid::DrawRow(ImDrawList& dl, const FileGridItem& item, const ImRect& rect, size_t index) const {
		if (index % 2 == 1) dl.AddRectFilled(rect.Min, rect.Max, U32(m_Style.stripeColor));
		const float h = rect.GetHeight();
		const float iconSide = h - 8.0f;
		const float textY = rect.Min.y + (h - ImGui::GetTextLineHeight()) * 0.5f;
		float x = rect.Min.x + 8.0f;

		// Small picture when there is one, else the icon
		if (item.thumbnail && item.thumbnail->GetRendererID() && !item.isDirectory)
			dl.AddImageRounded(TextureId(item.thumbnail), ImVec2(x, rect.Min.y + 4.0f), ImVec2(x + iconSide, rect.Min.y + 4.0f + iconSide),
				ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 2.0f);
		else if (item.isDirectory)
			DrawFolderIcon(&dl, ImVec2(x, rect.Min.y + 4.0f), iconSide, FolderStyle(item, false));
		else
			DrawIcon(&dl, item.icon, ImVec2(x, rect.Min.y + 4.0f), iconSide, U32(item.typeColor));
		x += iconSide + 8.0f;

		const float typeColumn = rect.Min.x + rect.GetWidth() * 0.58f;
		const float detailColumn = rect.Min.x + rect.GetWidth() * 0.80f;
		dl.AddText(ImVec2(x, textY), U32(m_Style.textColor), FitText(item.name, typeColumn - x - 8.0f).c_str());
		dl.AddCircleFilled(ImVec2(typeColumn + 4.0f, rect.Min.y + h * 0.5f), 3.0f, U32(item.typeColor));
		dl.AddText(ImVec2(typeColumn + 14.0f, textY), U32(m_Style.mutedColor), item.typeLabel.c_str());
		dl.AddText(ImVec2(detailColumn, textY), U32(m_Style.mutedColor), FitText(item.detail, rect.Max.x - detailColumn - 8.0f).c_str());
	}

	void FileGrid::DrawState(ImDrawList& dl, const ImRect& rect, bool selected, bool hovered, bool dropTarget) const {
		const float rounding = m_Style.view == FileGridView::List ? 0.0f : m_Style.cardRounding;
		if (dropTarget) {
			dl.AddRectFilled(rect.Min, rect.Max, U32(Alpha(m_Style.dropTargetColor, 0.15f)), rounding);
			dl.AddRect(rect.Min, rect.Max, U32(m_Style.dropTargetColor), rounding, 0, 2.0f);
		}
		else if (selected) {
			dl.AddRectFilled(rect.Min, rect.Max, U32(m_Style.selectedFillColor), rounding);
			if (m_Style.view == FileGridView::Grid) dl.AddRect(rect.Min, rect.Max, U32(m_Style.selectedBorderColor), rounding, 0, 2.0f);
		}
		else if (hovered) {
			dl.AddRectFilled(rect.Min, rect.Max, U32(m_Style.hoverColor), rounding);
		}
	}

	// ============================================================================
	// SELECTION AND DRAG AND DROP
	// ============================================================================

	ImRect FileGrid::SelectionRectangle() const {
		return ImRect(ImVec2(std::min(m_SelectionStart.x, m_SelectionEnd.x), std::min(m_SelectionStart.y, m_SelectionEnd.y)),
			ImVec2(std::max(m_SelectionStart.x, m_SelectionEnd.x), std::max(m_SelectionStart.y, m_SelectionEnd.y)));
	}

	void FileGrid::UpdateSelectionRectangle(std::set<std::string>&) {
		if (!m_IsSelecting) return;
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_SelectionEnd = ImGui::GetMousePos();
		if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) { m_IsSelecting = false; return; }
		const ImRect r = SelectionRectangle();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(r.Min, r.Max, U32(m_Style.selectionRectFill));
		dl->AddRect(r.Min, r.Max, U32(m_Style.selectionRectBorder), 0.0f, 0, 1.5f);
	}

	void FileGrid::DragSource(const FileGridItem& item, const std::set<std::string>& selectedItems) const {
		if (!ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) return;
		const bool many = selectedItems.count(item.path.string()) && selectedItems.size() > 1;
		if (many) {
			std::string paths;
			for (const std::string& path : selectedItems) paths += path + "\n";   // full paths, one per line
			ImGui::SetDragDropPayload("CONTENT_BROWSER_ITEMS", paths.c_str(), paths.size() + 1);
			ImGui::Text("%d items", static_cast<int>(selectedItems.size()));
		}
		else {
			ContentBrowserPayload payload = {};
			strncpy_s(payload.FilePath, item.path.string().c_str(), _TRUNCATE);
			std::string ext = item.path.extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			strncpy_s(payload.Extension, ext.c_str(), _TRUNCATE);
			payload.IsDirectory = item.isDirectory;
			payload.ItemCount = 1;
			ImGui::SetDragDropPayload("CONTENT_BROWSER_ITEM", &payload, sizeof(payload));
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			if (item.isDirectory) DrawFolderIcon(ImGui::GetWindowDrawList(), pos, 16.0f, FolderStyle(item, false));
			else DrawIcon(ImGui::GetWindowDrawList(), item.icon, pos, 16.0f, U32(item.typeColor));
			ImGui::Dummy(ImVec2(20.0f, 16.0f));
			ImGui::SameLine();
			ImGui::Text("%s", item.name.c_str());
		}
		ImGui::EndDragDropSource();
	}

	void FileGrid::DropTarget(const FileGridItem& item, const FileGridCallbacks& callbacks) const {
		if (!ImGui::BeginDragDropTarget()) return;
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
			if (callbacks.onItemDropped) callbacks.onItemDropped(item.path, payload->Data, payload->DataSize);
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEMS"))
			if (callbacks.onMultiItemDropped) callbacks.onMultiItemDropped(item.path, std::string(static_cast<const char*>(payload->Data)));
		ImGui::EndDragDropTarget();
	}

} // namespace Lunex::UI
