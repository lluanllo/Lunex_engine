/**
 * @file DirectoryTree.cpp
 * @brief Directory Tree Component Implementation
 */

#include "stpch.h"
#include "DirectoryTree.h"
#include "../UILayout.h"
#include "../Icons/Icons.h"
#include "../Icons/FolderIcon.h"

namespace Lunex::UI {

	void DirectoryTree::Render(const std::filesystem::path& rootPath,
							   const std::string& rootLabel,
							   const std::filesystem::path& currentDirectory,
							   const DirectoryTreeCallbacks& callbacks) {
		ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, m_Style.indentSpacing);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, m_Style.itemSpacing));
		
		AddSpacing(SpacingValues::SM);
		
		// Section label
		{
			ScopedColor labelColor(ImGuiCol_Text, m_Style.labelColor);
			Indent(8);
			ImGui::TextUnformatted("FOLDERS");
			Unindent(8);
		}
		
		AddSpacing(SpacingValues::XS);
		
		// Tree colors
		ScopedColor colors({
			{ImGuiCol_Header, m_Style.headerColor},
			{ImGuiCol_HeaderHovered, m_Style.hoverColor},
			{ImGuiCol_HeaderActive, m_Style.selectedColor},
			{ImGuiCol_Text, m_Style.textColor}
		});
		
		// Root node
		ImGuiTreeNodeFlags rootFlags = ImGuiTreeNodeFlags_OpenOnArrow |
									   ImGuiTreeNodeFlags_SpanAvailWidth |
									   ImGuiTreeNodeFlags_DefaultOpen |
									   ImGuiTreeNodeFlags_FramePadding;
		
		if (currentDirectory == rootPath) {
			rootFlags |= ImGuiTreeNodeFlags_Selected;
		}
		
		ImVec2 rootCursorPos = ImGui::GetCursorScreenPos();
		
		// Add spacing for icon
		std::string displayRootLabel = "   " + rootLabel;
		bool rootOpened = ImGui::TreeNodeEx(displayRootLabel.c_str(), rootFlags);
		
		RenderFolderIcon(rootCursorPos, currentDirectory == rootPath);
		
		// Handle drag-drop on root
		HandleDragDropTarget(rootPath, callbacks);
		
		// Handle click on root
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
			if (callbacks.onDirectorySelected) {
				callbacks.onDirectorySelected(rootPath);
			}
		}
		
		if (rootOpened) {
			// Render subdirectories
			for (auto& entry : std::filesystem::directory_iterator(rootPath)) {
				if (entry.is_directory()) {
					RenderDirectoryNode(entry.path(), currentDirectory, callbacks);
				}
			}
			ImGui::TreePop();
		}
		
		ImGui::PopStyleVar(2);
	}
	
	void DirectoryTree::RenderDirectoryNode(const std::filesystem::path& path,
											const std::filesystem::path& currentDirectory,
											const DirectoryTreeCallbacks& callbacks) {
		std::string dirName = path.filename().string();
		
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
								   ImGuiTreeNodeFlags_SpanAvailWidth |
								   ImGuiTreeNodeFlags_FramePadding;
		
		if (path == currentDirectory) {
			flags |= ImGuiTreeNodeFlags_Selected;
		}
		
		bool hasSubdirs = HasSubdirectories(path);
		if (!hasSubdirs) {
			flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		}
		
		ScopedID nodeID(dirName);
		
		// Add spacing for icon
		std::string displayName = "   " + dirName;
		ImVec2 cursorPos = ImGui::GetCursorScreenPos();
		
		bool opened = ImGui::TreeNodeEx(displayName.c_str(), flags);
		
		RenderFolderIcon(cursorPos, path == currentDirectory);
		
		// Handle drag-drop
		HandleDragDropTarget(path, callbacks);
		
		// Handle click
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
			if (callbacks.onDirectorySelected) {
				callbacks.onDirectorySelected(path);
			}
		}
		
		if (opened && hasSubdirs) {
			for (auto& entry : std::filesystem::directory_iterator(path)) {
				if (entry.is_directory()) {
					RenderDirectoryNode(entry.path(), currentDirectory, callbacks);
				}
			}
			ImGui::TreePop();
		}
	}
	
	void DirectoryTree::RenderFolderIcon(ImVec2 cursorPos, bool open) {
		const float y = cursorPos.y + (ImGui::GetFrameHeight() - m_Style.iconSize) * 0.5f;
		FolderIconStyle style;
		style.Color = m_Style.folderColor.ToImU32();
		style.Open = open;
		DrawFolderIcon(ImGui::GetWindowDrawList(), ImVec2(cursorPos.x + m_Style.arrowWidth, y), m_Style.iconSize, style);
	}
	
	bool DirectoryTree::HasSubdirectories(const std::filesystem::path& path) {
		for (auto& entry : std::filesystem::directory_iterator(path)) {
			if (entry.is_directory()) {
				return true;
			}
		}
		return false;
	}
	
	void DirectoryTree::HandleDragDropTarget(const std::filesystem::path& targetPath,
											 const DirectoryTreeCallbacks& callbacks) {
		if (!ImGui::BeginDragDropTarget()) return;
		
		// Visual highlight
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		ImVec2 itemMin = ImGui::GetItemRectMin();
		ImVec2 itemMax = ImGui::GetItemRectMax();
		
		ImU32 highlightColor = IM_COL32(217, 130, 43, 60);
		drawList->AddRectFilled(itemMin, itemMax, highlightColor);
		
		ImU32 borderColor = IM_COL32(217, 130, 43, 200);
		drawList->AddRect(itemMin, itemMax, borderColor, 0.0f, 0, 2.0f);
		
		// Accept single item
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(
			"CONTENT_BROWSER_ITEM",
			ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) {
			
			if (payload->IsDelivery() && callbacks.onSingleItemDropped) {
				callbacks.onSingleItemDropped(targetPath, payload->Data, payload->DataSize);
			}
		}
		
		// Accept multiple items
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(
			"CONTENT_BROWSER_ITEMS",
			ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) {
			
			if (payload->IsDelivery() && callbacks.onFilesDropped) {
				std::string payloadData((const char*)payload->Data);
				callbacks.onFilesDropped(targetPath, payloadData);
			}
		}
		
		ImGui::EndDragDropTarget();
	}
	
} // namespace Lunex::UI
