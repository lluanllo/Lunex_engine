#include "stpch.h"
#include "DataTablePanel.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"

#include "../Editor/Undo/UndoDocuments.h"
#include "Log/Log.h"
#include "Panels/BehaviorTreePanel.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"

#include "UI/Graph/NodeWidgets.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/UICore.h"
#include "UI/UILayout.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace Lunex {

	namespace {
		// A name that is only taken when the field is left; true then
		bool NameField(const char* id, const std::string& now, std::string& typed) {
			char buffer[128];
			strncpy_s(buffer, now.c_str(), sizeof(buffer) - 1);
			ImGui::InputText(id, buffer, sizeof(buffer));
			if (!ImGui::IsItemDeactivatedAfterEdit() || now == buffer) return false;
			typed = buffer;
			return true;
		}

		bool TextField(const char* id, const char* hint, std::string& text) {
			char buffer[1024];
			strncpy_s(buffer, text.c_str(), sizeof(buffer) - 1);
			if (!ImGui::InputTextWithHint(id, hint, buffer, sizeof(buffer))) return false;
			text = buffer;
			return true;
		}

		bool ValueField(const char* id, const std::string& type, std::string& value) {
			if (type == "Text") return TextField(id, "", value);
			if (type == "Float") {
				// (as it is written in the file: 25, not 25.000)
				float number = std::strtof(value.c_str(), nullptr);
				if (!ImGui::DragFloat(id, &number, std::max(std::abs(number) * 0.01f, 0.01f), 0.0f, 0.0f, "%.7g")) return false;
				char text[32];
				snprintf(text, sizeof(text), "%.7g", number);
				value = text;
				return true;
			}
			if (type != "Asset") return UI::VariableField(id, type, value);
			bool changed = TextField(id, "drop a file", value);
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					value = BehaviorTreePanel::Stored(static_cast<const ContentBrowserPayload*>(payload->Data)->FilePath);
					changed = true;
				}
				ImGui::EndDragDropTarget();
			}
			if (!value.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", value.c_str());
			return changed;
		}

		float WidthOf(const std::string& type) {
			return type == "Bool" ? 80.0f : type == "Float" || type == "Int" ? 100.0f : type == "Text" ? 180.0f : 220.0f;
		}

		bool Contains(const std::string& text, const std::string& part) {
			return std::search(text.begin(), text.end(), part.begin(), part.end(),
				[](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); }) != text.end();
		}
	}

	// ------------------------------------------------------------------ file

	void DataTablePanel::Open(const std::filesystem::path& path) {
		if (!s_Instance) return;
		DataTablePanel& p = *s_Instance;
		const auto table = DataTableAsset::GetOrLoad(path);
		if (!table) { LNX_LOG_ERROR("Cannot open the data table {0}", path.string()); return; }
		if (table != p.m_Table) {
			if (p.m_Table && p.m_Table->IsDirty()) p.Save();
			p.m_Table = table;
			p.m_Search.clear();
		}
		p.m_Open = true;
		p.m_Focus = 3;
	}

	std::filesystem::path DataTablePanel::CreateIn(const std::filesystem::path& folder, const std::string& name) {
		std::filesystem::path path = folder / (name + DataTableExtension);
		for (int i = 1; std::filesystem::exists(path); i++) path = folder / (name + "_" + std::to_string(i) + DataTableExtension);
		if (!DataTableAsset::CreateNew(path)) { LNX_LOG_ERROR("Cannot create {0}", path.string()); return {}; }
		LNX_LOG_INFO("Data table created: {0}", path.string());
		return path;
	}

	void DataTablePanel::Save() {
		if (m_Table && !m_Table->Save()) LNX_LOG_ERROR("Failed to save the data table {0}", m_Table->Path.string());
	}

	// ------------------------------------------------------------------ frame

	void DataTablePanel::CollectDocuments(OpenDocuments& out) {
		if (!m_Table) return;
		out.push_back({ m_Table->Path, m_Table->IsDirty(), [this] { Save(); return !m_Table->IsDirty(); }, [this] { return m_Table->ToText(); }, [this] {
			m_Table->Forget();
			m_Table = nullptr;
			m_Open = false;
		} });
	}

	void DataTablePanel::OnImGuiRender() {
		if (!m_Open || !m_Table) return;
		UndoDocuments::TrackTable(m_Table);
		const std::string title = "Data Table - " + m_Table->Path.stem().string() + (m_Table->IsDirty() ? " *" : "") + "###DataTablePanel";
		bool open = true;
		if (UI::BeginGraphWindow(title.c_str(), open, m_Focus)) {
			Shortcuts::ActivateIfFocused(ShortcutScope::DataTableEditor);
			if (Shortcuts::Pressed("DataTable.Save")) Save();
			DrawToolbar();
			DrawGrid();
		}
		ImGui::End();
		if (!open) {
			if (m_Table->IsDirty()) Save();
			m_Open = false;
		}
	}

	void DataTablePanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		if (ImGui::Button("Save")) Save();
		ImGui::SameLine();
		if (ImGui::Button("Add Row")) { m_Table->AddRow(m_Table->FreeRowName("Row")); m_Search.clear(); m_ToNewRow = true; }
		ImGui::SameLine();
		if (ImGui::Button("Add Column")) ImGui::OpenPopup("##addcolumn");
		if (UI::PickerMenu::Begin("##addcolumn")) {
			std::vector<UI::PickerItem> items;
			for (const std::string& type : DataTableAsset::Types()) {
				const char* help = type == "Float" ? "A number with decimals" : type == "Int" ? "A whole number" : type == "Bool" ? "On or off"
					: type == "Text" ? "A line of text" : type == "Vector" ? "Three numbers (x, y, z)" : type == "Color" ? "A colour with alpha"
					: type == "Asset" ? "A file of the project, dropped on the cell" : "";
				items.push_back({ "Column types", type, help, UI::Icon::Plus, IM_COL32(150, 190, 255, 255),
					[this, &type] { m_Table->AddColumn({ m_Table->FreeColumnName(type), type, "" }); } });
			}
			UI::PickerMenu::Draw("AddColumn", "What does the column hold?", items);
			UI::PickerMenu::End();
		}
		ImGui::SameLine();
		if (ImGui::Button("Copy All")) ImGui::SetClipboardText(m_Table->ToTabs().c_str());
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("The whole table as text a spreadsheet can paste");
		ImGui::SameLine();
		if (ImGui::Button("Paste")) Paste();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Cells copied from a spreadsheet, with the column names in the first line and\nthe row names in the first column. Rows and columns that exist are changed, the others added");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(180.0f);
		TextField("##search", "Find a row", m_Search);
		ImGui::SameLine();
		ImGui::TextDisabled("%d rows, %d columns", static_cast<int>(m_Table->Rows().size()), static_cast<int>(m_Table->Columns().size()));
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	void DataTablePanel::Paste() {
		const char* text = ImGui::GetClipboardText();
		const int lines = text ? m_Table->FromTabs(text) : 0;
		if (lines > 0) LNX_LOG_INFO("Data table: {0} rows pasted", lines);
		else LNX_LOG_WARN("Data table: the clipboard has no cells (it needs a first line with the column names)");
	}

	// ------------------------------------------------------------------ grid

	void DataTablePanel::DrawGrid() {
		const int columns = static_cast<int>(m_Table->Columns().size());
		constexpr int kMost = 500;   // (of ImGui: 511 and the name)
		const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
		// (another table is another grid: its widths are its own)
		ImGui::PushID(m_Table->Path.string().c_str());
		if (ImGui::BeginTable("##grid", std::min(columns, kMost) + 1, flags, ImVec2(0, ImGui::GetContentRegionAvail().y))) {
			ImGui::TableSetupScrollFreeze(1, 1);
			ImGui::TableSetupColumn("Row", ImGuiTableColumnFlags_WidthFixed, 170.0f);
			for (int c = 0; c < std::min(columns, kMost); c++) ImGui::TableSetupColumn(m_Table->Columns()[static_cast<size_t>(c)].Name.c_str(), ImGuiTableColumnFlags_WidthFixed, WidthOf(m_Table->Columns()[static_cast<size_t>(c)].Type));

			ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
			ImGui::TableSetColumnIndex(0);
			ImGui::TableHeader("Row");
			// (a menu can take a column away: the count is asked for again)
			for (int c = 0; c < std::min(columns, kMost) && c < static_cast<int>(m_Table->Columns().size()); c++) {
				ImGui::PushID(c);
				if (ImGui::TableSetColumnIndex(c + 1)) DrawHeader(c);
				ImGui::PopID();
			}

			std::vector<int> shown;
			for (int r = 0; r < static_cast<int>(m_Table->Rows().size()); r++)
				if (m_Search.empty() || Contains(m_Table->Rows()[static_cast<size_t>(r)].Name, m_Search)) shown.push_back(r);
			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(shown.size()));
			if (m_ToNewRow && !shown.empty()) clipper.IncludeItemByIndex(static_cast<int>(shown.size()) - 1);
			while (clipper.Step()) {
				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
					const int r = shown[static_cast<size_t>(i)];
					if (r >= static_cast<int>(m_Table->Rows().size())) break;
					ImGui::PushID(r);
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex(0);
					DrawRowName(r);
					for (int c = 0; c < std::min(columns, kMost) && c < static_cast<int>(m_Table->Columns().size()) && r < static_cast<int>(m_Table->Rows().size()); c++) {
						if (!ImGui::TableSetColumnIndex(c + 1)) continue;
						ImGui::PushID(c);
						DrawCell(r, c);
						ImGui::PopID();
					}
					if (m_ToNewRow && i == static_cast<int>(shown.size()) - 1) { ImGui::SetScrollHereY(1.0f); m_ToNewRow = false; }
					ImGui::PopID();
				}
			}
			ImGui::EndTable();
		}
		ImGui::PopID();
	}

	void DataTablePanel::DrawHeader(int column) {
		const DataTableColumn c = m_Table->Columns()[static_cast<size_t>(column)];   // (the menu changes it)
		ImGui::TableHeader(c.Name.c_str());
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s. Right click: name, type, default...", c.Type.c_str());
		namespace Menu = UI::ContextMenu;
		if (!Menu::BeginForLastItem("##column")) return;
		std::string typed;
		ImGui::SetNextItemWidth(200.0f);
		if (NameField("Name", c.Name, typed) && !m_Table->RenameColumn(column, typed)) LNX_LOG_WARN("Data table: there is already a column '{0}'", typed);
		ImGui::SetNextItemWidth(200.0f);
		if (ImGui::BeginCombo("Type", c.Type.c_str())) {
			for (const std::string& type : DataTableAsset::Types()) if (ImGui::Selectable(type.c_str(), type == c.Type)) m_Table->SetColumnType(column, type);
			ImGui::EndCombo();
		}
		std::string value = c.Default;
		ImGui::SetNextItemWidth(200.0f);
		if (ValueField("New rows", c.Type, value)) m_Table->SetColumnDefault(column, value);
		ImGui::Separator();
		if (Menu::Item("Move Left", UI::Icon::Back, nullptr, column > 0)) m_Table->MoveColumn(column, column - 1);
		if (Menu::Item("Move Right", UI::Icon::Forward, nullptr, column + 1 < static_cast<int>(m_Table->Columns().size()))) m_Table->MoveColumn(column, column + 1);
		ImGui::Separator();
		if (Menu::DangerItem("Delete Column", UI::Icon::Trash)) m_Table->RemoveColumn(column);
		Menu::End();
	}

	void DataTablePanel::DrawRowName(int row) {
		const std::string name = m_Table->Rows()[static_cast<size_t>(row)].Name;
		std::string typed;
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (NameField("##name", name, typed) && !m_Table->RenameRow(row, typed)) LNX_LOG_WARN("Data table: there is already a row '{0}'", typed);
		namespace Menu = UI::ContextMenu;
		if (!Menu::BeginForLastItem("##row")) return;
		if (Menu::Item("Duplicate Row", UI::Icon::Duplicate)) m_Table->DuplicateRow(row);
		if (Menu::Item("Insert Row Above", UI::Icon::Plus)) m_Table->AddRow(m_Table->FreeRowName("Row"), row);
		if (Menu::Item("Move Up", UI::Icon::Up, nullptr, row > 0)) m_Table->MoveRow(row, row - 1);
		if (Menu::Item("Move Down", UI::Icon::ChevronDown, nullptr, row + 1 < static_cast<int>(m_Table->Rows().size()))) m_Table->MoveRow(row, row + 1);
		ImGui::Separator();
		if (Menu::DangerItem("Delete Row", UI::Icon::Trash)) m_Table->RemoveRow(row);
		Menu::End();
	}

	void DataTablePanel::DrawCell(int row, int column) {
		std::string value = m_Table->Rows()[static_cast<size_t>(row)].Cells[static_cast<size_t>(column)];
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ValueField("##value", m_Table->Columns()[static_cast<size_t>(column)].Type, value)) m_Table->SetCell(row, column, value);
	}

}
