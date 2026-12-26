#include "stpch.h"
#include "Panels/UIEditorPanel.h"
#include "UI/Controls/ContextMenu.h"

#include "Interface/UIText.h"
#include "Project/Project.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

// UI editor: values of the variables while the interface is tried, and the table of translations

namespace Lunex {

	namespace {
		// Names used by the texts and the bindings of a scene
		std::set<std::string> UsedNames(Scene& scene) {
			static const std::set<std::string> words = { "and", "or", "not", "if", "else", "True", "False", "pi" };
			std::set<std::string> names;
			auto read = [&](const std::string& s) {
				for (size_t i = 0; i < s.size();) {
					const unsigned char c = static_cast<unsigned char>(s[i]);
					if (std::isdigit(c)) { while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '.')) i++; continue; }
					if (!std::isalpha(c) && c != '_') { i++; continue; }
					size_t end = i;
					while (end < s.size() && (std::isalnum(static_cast<unsigned char>(s[end])) || s[end] == '_' || s[end] == '.')) end++;
					const std::string name = s.substr(i, end - i);
					const size_t next = s.find_first_not_of(' ', end);
					if (!words.count(name) && !(next != std::string::npos && s[next] == '(')) names.insert(name);
					i = end;
				}
			};
			auto text = [&](const std::string& s) {
				const std::string shown = s.size() > 1 && s[0] == '#' ? Localization::Get(s.substr(1)) : s;
				for (size_t open = shown.find('{'); open != std::string::npos; open = shown.find('{', open + 1)) {
					const size_t close = shown.find('}', open);
					if (close == std::string::npos) break;
					const std::string inside = shown.substr(open + 1, close - open - 1);
					read(inside.substr(0, inside.find(':')));
				}
			};
			for (auto h : scene.GetAllEntitiesWith<UIElementComponent>()) {
				const auto& e = Entity{ h, &scene }.GetComponent<UIElementComponent>();
				text(e.Text);
				read(e.ValueBinding);
				read(e.VisibleBinding);
				read(e.EnabledBinding);
			}
			return names;
		}

		bool Cell(const char* id, std::string& value) {
			char buffer[1024];
			strncpy_s(buffer, value.c_str(), _TRUNCATE);
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (!ImGui::InputText(id, buffer, sizeof(buffer))) return false;
			value = buffer;
			return true;
		}
	}

	void UIEditorPanel::DrawVariables() {
		if (!m_Preview) {
			const auto names = UsedNames(*m_Scene);
			ImGui::TextDisabled("The game sets them with ui.Set(\"name\", value) or the Set UI Variable node. \"Try it\" lets you change them here.");
			std::string list;
			for (const auto& name : names) list += (list.empty() ? "" : ", ") + name;
			ImGui::TextWrapped("%s", list.empty() ? "No element uses a variable yet: write {score} in a text or fill in a binding." : ("Used by this interface: " + list).c_str());
			return;
		}
		auto names = UsedNames(*m_Preview);
		for (const auto& name : UIData::Names()) names.insert(name);
		if (!ImGui::BeginTable("##variables", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY, ImVec2(0.0f, ImGui::GetContentRegionAvail().y))) return;
		ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 220.0f);
		for (const std::string& name : names) {
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::PushID(name.c_str());
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(name.c_str());
			ImGui::TableNextColumn();
			std::string value = UIData::Text(name);
			if (Cell("##value", value)) {
				char* end = nullptr;
				const double number = std::strtod(value.c_str(), &end);
				if (!value.empty() && end && *end == 0) UIData::Set(name, number);
				else UIData::Set(name, value);
			}
			ImGui::PopID();
		}
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::InputTextWithHint("##new", "New variable", m_VariableName, sizeof(m_VariableName), ImGuiInputTextFlags_EnterReturnsTrue) && m_VariableName[0]) {
			UIData::Set(m_VariableName, 0.0);
			m_VariableName[0] = 0;
		}
		ImGui::EndTable();
	}

	void UIEditorPanel::DrawTranslations() {
		if (!Project::GetActive()) { ImGui::TextDisabled("Open a project first"); return; }
		const std::filesystem::path folder = Project::GetActiveAssetDirectory() / "Localization";
		std::error_code ec;

		// ---- Files
		auto load = [&] {
			m_Table.clear();
			m_TableDirty = false;
			if (m_TableFile >= static_cast<int>(m_TableFiles.size())) return;
			std::ifstream in(folder / m_TableFiles[static_cast<size_t>(m_TableFile)], std::ios::binary);
			std::stringstream text;
			text << in.rdbuf();
			m_Table = Localization::ParseCsv(text.str());
			if (m_Table.empty() || m_Table[0].size() < 2) m_Table = { { "key", "en" } };
		};
		auto refresh = [&] {
			m_TableFiles.clear();
			for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) if (entry.path().extension() == ".csv") m_TableFiles.push_back(entry.path().filename().string());
			std::sort(m_TableFiles.begin(), m_TableFiles.end());
			m_TableFile = std::clamp(m_TableFile, 0, std::max(static_cast<int>(m_TableFiles.size()) - 1, 0));
			load();
		};
		if (m_TableFolder != folder.string()) { m_TableFolder = folder.string(); m_TableFile = 0; refresh(); }
		if (m_TableFiles.empty()) {
			ImGui::TextDisabled("Texts written as #key show the translation of that key.");
			if (ImGui::Button("Create Localization/texts.csv")) {
				std::filesystem::create_directories(folder, ec);
				std::ofstream(folder / "texts.csv", std::ios::binary) << "key,en,es\nmenu.play,Play,Jugar\nmenu.options,Options,Opciones\nmenu.quit,Quit,Salir\n";
				refresh();
			}
			return;
		}
		ImGui::SetNextItemWidth(160.0f);
		if (ImGui::BeginCombo("##file", m_TableFiles[static_cast<size_t>(m_TableFile)].c_str())) {
			for (int i = 0; i < static_cast<int>(m_TableFiles.size()); i++) if (ImGui::Selectable(m_TableFiles[static_cast<size_t>(i)].c_str(), i == m_TableFile)) { m_TableFile = i; load(); }
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		if (ImGui::Button("Reload")) refresh();
		ImGui::SameLine();
		ImGui::SetNextItemWidth(160.0f);
		ImGui::InputTextWithHint("##filter", "Search", m_Filter, sizeof(m_Filter));
		ImGui::SameLine();
		ImGui::SetNextItemWidth(70.0f);
		if (ImGui::InputTextWithHint("##language", "fr, de...", m_NewName, sizeof(m_NewName), ImGuiInputTextFlags_EnterReturnsTrue) && m_NewName[0]) {
			const std::string code = m_NewName;
			if (std::find(m_Table[0].begin(), m_Table[0].end(), code) == m_Table[0].end()) { m_Table[0].push_back(code); m_TableDirty = true; }
			m_NewName[0] = 0;
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a language: its code and Enter");

		// ---- Table
		const int columns = static_cast<int>(std::min<size_t>(m_Table[0].size(), 32));
		if (ImGui::BeginTable("##translations", columns, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0.0f, ImGui::GetContentRegionAvail().y))) {
			ImGui::TableSetupScrollFreeze(1, 1);
			for (int c = 0; c < columns; c++) ImGui::TableSetupColumn(m_Table[0][static_cast<size_t>(c)].c_str());
			ImGui::TableHeadersRow();
			int remove = -1;
			for (size_t r = 1; r < m_Table.size(); r++) {
				auto& row = m_Table[r];
				row.resize(std::max(row.size(), m_Table[0].size()));
				if (m_Filter[0] && std::none_of(row.begin(), row.end(), [&](const std::string& cell) { return cell.find(m_Filter) != std::string::npos; })) continue;
				ImGui::TableNextRow();
				ImGui::PushID(static_cast<int>(r));
				for (int c = 0; c < columns; c++) {
					ImGui::TableNextColumn();
					ImGui::PushID(c);
					const bool missing = c > 0 && row[static_cast<size_t>(c)].empty();
					if (missing) ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.45f, 0.16f, 0.12f, 0.55f));
					m_TableDirty |= Cell("##cell", row[static_cast<size_t>(c)]);
					if (missing) ImGui::PopStyleColor();
					if (c == 0 && UI::ContextMenu::BeginForLastItem("##row")) {
						if (UI::ContextMenu::Item("Copy as #key", UI::Icon::File)) ImGui::SetClipboardText(("#" + row[0]).c_str());
						ImGui::Separator();
						if (UI::ContextMenu::DangerItem("Delete row", UI::Icon::Trash)) remove = static_cast<int>(r);
						UI::ContextMenu::End();
					}
					ImGui::PopID();
				}
				ImGui::PopID();
			}
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::InputTextWithHint("##newkey", "New key", m_NewText, sizeof(m_NewText), ImGuiInputTextFlags_EnterReturnsTrue) && m_NewText[0]) {
				m_Table.push_back(std::vector<std::string>(m_Table[0].size()));
				m_Table.back()[0] = m_NewText;
				m_NewText[0] = 0;
				m_TableDirty = true;
			}
			ImGui::EndTable();
			if (remove > 0) { m_Table.erase(m_Table.begin() + remove); m_TableDirty = true; }
		}
		// Written when the cell is left; the interface reads it again by itself
		if (m_TableDirty && !ImGui::IsAnyItemActive()) {
			std::ofstream(folder / m_TableFiles[static_cast<size_t>(m_TableFile)], std::ios::binary) << "\xEF\xBB\xBF" << Localization::WriteCsv(m_Table);
			m_TableDirty = false;
		}
	}

}
