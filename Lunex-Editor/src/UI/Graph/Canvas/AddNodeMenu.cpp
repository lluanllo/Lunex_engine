#include "stpch.h"
#include "AddNodeMenu.h"

#include "UI/Graph/NodeGraphStyle.h"
#include "UI/Graph/Operations/NodeWrangler.h"

#include <imgui_node_editor.h>

#include <algorithm>
#include <cctype>
#include <vector>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	namespace {
		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}
	}

	void AddNodeMenu::Open(const ImVec2& position, ID pin) {
		m_SpawnPos = position;
		m_PendingPin = pin;
		m_Open = true;
	}

	bool AddNodeMenu::Draw(NodeGraph& graph, const NodeGraphConfig& config, const ImVec2& canvasMouse) {
		bool changed = false;
		if (m_Open) {
			m_Search[0] = '\0';
			ImGui::OpenPopup("##AddNode");
			m_Open = false;
		}
		ImGui::SetNextWindowSizeConstraints(ImVec2(230, 0), ImVec2(420, 520));
		if (ImGui::BeginPopup("##AddNode")) {
			ImGui::TextDisabled("Add");
			if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();   // Blender: Esc cancels
			if (DrawEntries(graph, config)) changed = true;
			if (m_Search[0] == '\0' && config.DrawAddMenuExtra && config.DrawAddMenuExtra(graph, { canvasMouse.x, canvasMouse.y })) changed = true;
			ImGui::EndPopup();
		}
		else {
			m_PendingPin = 0;
		}
		return changed;
	}

	bool AddNodeMenu::Spawn(NodeGraph& graph, const std::string& typeName) {
		// Whole units, as the canvas keeps positions (a fraction would be rounded a frame later: a second undo step)
		Node* node = graph.AddNode(typeName, { std::floor(m_SpawnPos.x), std::floor(m_SpawnPos.y) });
		if (!node) return false;
		const ID nodeID = node->NodeID;
		ed::SetNodePosition(ed::NodeId(nodeID), ImVec2(node->Position.x, node->Position.y));
		// Connect to the pin the link was dragged from
		if (m_PendingPin) {
			NodeWrangler::ConnectToNode(graph, m_PendingPin, nodeID);
			m_PendingPin = 0;
		}
		return true;
	}

	bool AddNodeMenu::DrawEntries(NodeGraph& graph, const NodeGraphConfig& config) {
		const NodeRegistry* registry = graph.GetRegistry();
		if (!registry) return false;
		bool added = false;

		// Domain nodes first, then the built-in layout nodes (reroute)
		std::vector<const NodeTypeInfo*> types;
		for (const auto& typeName : registry->GetOrder()) if (const NodeTypeInfo* i = registry->Get(typeName)) types.push_back(i);
		const NodeRegistry& builtin = NodeGraph::GetBuiltinRegistry();
		for (const auto& typeName : builtin.GetOrder()) if (const NodeTypeInfo* i = builtin.Get(typeName)) types.push_back(i);

		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(220.0f);
		ImGui::InputTextWithHint("##search", "Search...", m_Search, sizeof(m_Search));
		ImGui::Separator();

		auto usable = [&](const NodeTypeInfo* info) {
			return info && !info->HiddenInMenu && !(info->Unique && graph.FindNodeByType(info->TypeName))
				&& (!config.FilterNodeType || config.FilterNodeType(graph, *info));
		};

		const std::string query = Lower(m_Search);
		if (!query.empty()) {
			int shown = 0;
			for (const NodeTypeInfo* info : types) {
				if (!usable(info) || Lower(info->Title).find(query) == std::string::npos) continue;
				const std::string label = info->Title + "  (" + info->Category + ")";
				if (ImGui::MenuItem(label.c_str()) || (shown == 0 && ImGui::IsKeyPressed(ImGuiKey_Enter))) {
					added = Spawn(graph, info->TypeName);
					ImGui::CloseCurrentPopup();
					break;
				}
				shown++;
			}
			if (shown == 0) ImGui::TextDisabled("No match");
			return added;
		}

		// Categories in registration order
		std::vector<std::string> categories;
		for (const NodeTypeInfo* info : types)
			if (usable(info) && std::find(categories.begin(), categories.end(), info->Category) == categories.end())
				categories.push_back(info->Category);
		for (const auto& category : categories) {
			const ImVec4 c = CategoryColor(category);
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(std::min(1.0f, c.x + 0.45f), std::min(1.0f, c.y + 0.45f), std::min(1.0f, c.z + 0.45f), 1.0f));
			const bool open = ImGui::BeginMenu(category.c_str());
			ImGui::PopStyleColor();
			if (!open) continue;
			for (const NodeTypeInfo* info : types) {
				if (!usable(info) || info->Category != category) continue;
				if (ImGui::MenuItem(info->Title.c_str())) added = Spawn(graph, info->TypeName);
				if (!info->Description.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", info->Description.c_str());
			}
			ImGui::EndMenu();
		}
		return added;
	}

}
