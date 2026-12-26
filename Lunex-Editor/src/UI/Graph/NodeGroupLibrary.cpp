#include "stpch.h"
#include "NodeGroupLibrary.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Controls/ContextMenu.h"

#include "Log/Log.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace Lunex::UI {

	using namespace Graph;

	namespace {
		std::string ReadText(const std::filesystem::path& file) {
			std::ifstream in(file);
			std::stringstream text;
			text << in.rdbuf();
			return text.str();
		}

		// The name of a group without what a file name cannot have
		std::string FileName(std::string name) {
			for (char& c : name) if (strchr("<>:\"/\\|?*", c) || static_cast<unsigned char>(c) < 32) c = '_';
			while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
			return name;
		}
	}

	NodeGroupLibrary::NodeGroupLibrary(NodeGraphEditor& editor, Config config, std::function<std::shared_ptr<NodeGraph>()> root, std::function<void()> onChanged)
		: m_Editor(editor), m_Config(std::move(config)), m_Root(std::move(root)), m_OnChanged(std::move(onChanged)) {
		m_Editor.Config.DrawAddMenuExtra = [this](NodeGraph& g, const glm::vec2& at) { return DrawAddMenu(g, at); };
		m_Editor.Config.OnSaveGroup = [this](NodeGraph& g, ID node) { RequestSave(g, node); };
		m_Editor.Config.DrawNodeMenuExtra = [this](NodeGraph& g, ID node) {
			const Node* n = g.FindNode(node);
			if (!n || !n->IsGroup()) return false;
			ImGui::Separator();
			if (ContextMenu::Item("Open group", Icon::FolderOpen, "Tab")) m_Editor.EnterGroup(node);
			if (ContextMenu::Item("Save group...", Icon::Save)) RequestSave(g, node);
			return false;
		};
	}

	std::filesystem::path NodeGroupLibrary::ProjectFolder() const { return m_ProjectAssets.empty() ? std::filesystem::path() : m_ProjectAssets / m_Config.Folder; }

	std::filesystem::path NodeGroupLibrary::GlobalFolder() const {
		char* appData = nullptr;
		size_t len = 0;
		std::filesystem::path base;
		if (_dupenv_s(&appData, &len, "APPDATA") == 0 && appData) base = appData;
		free(appData);
		return base / "Lunex" / m_Config.Folder;
	}

	std::vector<NodeGroupLibrary::Entry> NodeGroupLibrary::List(const std::filesystem::path& folder) {
		std::vector<Entry> entries;
		std::error_code ec;
		if (folder.empty() || !std::filesystem::exists(folder, ec)) return entries;
		for (const auto& e : std::filesystem::recursive_directory_iterator(folder, ec))
			if (e.is_regular_file() && e.path().extension() == ".lunodegroup") entries.push_back({ e.path().stem().string(), e.path() });
		std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.Name < b.Name; });
		return entries;
	}

	bool NodeGroupLibrary::AppendFile(NodeGraph& graph, const std::filesystem::path& file, const glm::vec2& at) {
		const auto ids = graph.ImportNodes(ReadText(file), at);
		if (ids.empty()) { LNX_LOG_WARN("Nothing to append in {0}", file.string()); return false; }
		m_Editor.SelectAdded(ids);
		return true;
	}

	bool NodeGroupLibrary::DrawAddMenu(NodeGraph& g, const glm::vec2& at) {
		bool added = false;
		ImGui::Separator();
		// Groups of this asset
		std::vector<const Node*> groups;
		auto root = m_Root();
		if (root) for (const auto& n : root->GetNodes()) if (n.IsGroup()) groups.push_back(&n);
		if (!groups.empty() && ImGui::BeginMenu(("Group (this " + m_Config.AssetName + ")").c_str())) {
			for (const Node* n : groups) {
				ImGui::PushID(static_cast<int>(n->NodeID));
				const bool picked = ImGui::MenuItem(n->Title.c_str());
				ImGui::PopID();
				if (!picked) continue;
				const auto ids = g.ImportNodes(root->ExportNodes({ n->NodeID }), at);
				m_Editor.SelectAdded(ids);
				added |= !ids.empty();
				break;
			}
			ImGui::EndMenu();
		}
		auto library = [&](const char* title, const std::filesystem::path& folder) {
			const auto entries = List(folder);
			if (entries.empty() || !ImGui::BeginMenu(title)) return;
			for (const auto& e : entries)
				if (ImGui::MenuItem(e.Name.c_str())) added |= AppendFile(g, e.File, at);
			ImGui::EndMenu();
		};
		library("Group (project library)", ProjectFolder());
		library("Group (global library)", GlobalFolder());
		if (ImGui::MenuItem("Append from file...")) m_OpenAppend = true;
		return added;
	}

	// ============================================================================
	// POPUPS
	// ============================================================================

	void NodeGroupLibrary::RequestSave(NodeGraph& graph, ID node) {
		const Node* n = graph.FindNode(node);
		if (!n || !n->IsGroup()) return;
		m_SaveText = graph.ExportNodes({ node });
		strncpy_s(m_SaveName, n->Title.c_str(), sizeof(m_SaveName) - 1);
		if (m_ProjectAssets.empty()) m_SaveTarget = 1;
		m_SaveStatus.clear();
		m_OpenSave = true;
	}

	void NodeGroupLibrary::DrawPopups() {
		DrawSavePopup();
		DrawAppendPopup();
	}

	void NodeGroupLibrary::DrawSavePopup() {
		if (m_OpenSave) { m_OpenSave = false; ImGui::OpenPopup("Save node group"); }
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		if (!ImGui::BeginPopupModal("Save node group", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
		ImGui::TextDisabled("Name");
		ImGui::SetNextItemWidth(360.0f);
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		const bool enter = ImGui::InputText("##name", m_SaveName, sizeof(m_SaveName), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
		ImGui::Spacing();
		ImGui::BeginDisabled(m_ProjectAssets.empty());
		ImGui::RadioButton("This project", &m_SaveTarget, 0);
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::RadioButton("All projects", &m_SaveTarget, 1);
		const std::string name = FileName(m_SaveName);
		const std::filesystem::path file = (m_SaveTarget == 0 ? ProjectFolder() : GlobalFolder()) / (name + ".lunodegroup");
		std::error_code ec;
		const bool exists = !name.empty() && std::filesystem::exists(file, ec);
		ImGui::TextDisabled(exists ? "Replaces the saved group with this name" : "Available in the Add menu");
		if (!m_SaveStatus.empty()) ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.35f, 1.0f), "%s", m_SaveStatus.c_str());
		ImGui::Spacing();
		ImGui::BeginDisabled(name.empty());
		if (ImGui::Button(exists ? "Replace" : "Save", ImVec2(120, 0)) || (enter && !name.empty())) {
			std::filesystem::create_directories(file.parent_path(), ec);
			std::ofstream out(file);
			if (out << m_SaveText) {
				LNX_LOG_INFO("Node group saved: {0}", file.string());
				ImGui::CloseCurrentPopup();
			}
			else m_SaveStatus = "The file could not be written";
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	// Blender's Append: pick a file, choose which of its groups to bring
	void NodeGroupLibrary::DrawAppendPopup() {
		auto root = m_Root();
		if (m_OpenAppend) {
			m_OpenAppend = false;
			const std::string file = FileDialogs::OpenFile(m_Config.FileFilter);
			if (!file.empty() && root) {
				m_AppendItems.clear();
				m_AppendSource = file;
				for (auto& group : NodeGraph::ExtractGroups(ReadText(file), root->GetRegistry(), m_Config.OutputType))
					m_AppendItems.push_back({ group.Name, group.Text, m_AppendItems.empty() || group.Name != "All the nodes" });
				ImGui::OpenPopup("Append node groups");
			}
		}
		if (!ImGui::BeginPopupModal("Append node groups", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
		ImGui::TextDisabled("%s", m_AppendSource.c_str());
		ImGui::Separator();
		if (m_AppendItems.empty()) ImGui::TextUnformatted("This file has no node groups.");
		for (size_t i = 0; i < m_AppendItems.size(); i++) {
			ImGui::PushID(static_cast<int>(i));
			UI::Checkbox(m_AppendItems[i].Name.c_str(), &m_AppendItems[i].Selected);
			ImGui::PopID();
		}
		ImGui::Spacing();
		if (ImGui::Button("Append", ImVec2(120, 0))) {
			if (root) {
				NodeGraph& g = m_Editor.ResolveCurrentGraph(*root);
				std::vector<ID> added;
				float y = 0.0f;
				for (const auto& item : m_AppendItems) {
					if (!item.Selected) continue;
					const auto ids = g.ImportNodes(item.Text, { -300.0f, y });
					added.insert(added.end(), ids.begin(), ids.end());
					y += 260.0f;
				}
				if (!added.empty()) {
					m_Editor.SelectAdded(added);
					if (m_OnChanged) m_OnChanged();
				}
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

}
