#include "stpch.h"
#include "GroupNavigator.h"

#include <imgui_internal.h>
#include <imgui_node_editor.h>

#include <algorithm>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	bool GroupNavigator::ApplyRequests(NodeGraph& root) {
		if (!m_Enter && !m_ExitLevels) return false;
		const Node* group = m_Enter ? Resolve(root).FindNode(m_Enter) : nullptr;
		if (group && group->IsGroup()) m_Path.push_back(m_Enter);
		else if (m_ExitLevels) m_Path.resize(m_Path.size() - std::min<size_t>(m_Path.size(), m_ExitLevels));
		m_Enter = 0;
		m_ExitLevels = 0;
		return true;
	}

	NodeGraph& GroupNavigator::Resolve(NodeGraph& root) {
		NodeGraph* current = &root;
		for (size_t i = 0; i < m_Path.size(); i++) {
			Node* group = current->FindNode(m_Path[i]);
			if (!group || !group->Subgraph) { m_Path.resize(i); break; }
			current = group->Subgraph.get();
		}
		return *current;
	}

	void GroupNavigator::HandleInput(NodeGraph& graph, const std::vector<ID>& selection) {
		const ImGuiIO& io = ImGui::GetIO();
		if (io.WantTextInput) return;
		// Raw key state (ImGui may claim Tab), and also with the mouse outside the canvas while its window has focus
		const bool hovering = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
		const bool usable = hovering || (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
		auto isGroup = [&](ID id) { const Node* n = id ? graph.FindNode(id) : nullptr; return n && n->IsGroup(); };
		const ed::NodeId hovered = ed::GetHoveredNode();
		const ImGuiKeyData* tab = ImGui::GetKeyData(ImGuiKey_Tab);
		if (usable && tab->Down && tab->DownDuration == 0.0f && !io.KeyAlt) {
			ID target = 0;
			if (!io.KeyCtrl) {
				std::vector<ID> groups;
				for (ID id : selection) if (isGroup(id)) groups.push_back(id);
				if (groups.size() == 1) target = groups[0];
				else if (hovered && isGroup(hovered.Get())) target = hovered.Get();
				else if (!groups.empty()) target = groups[0];
			}
			if (target) m_Enter = target;
			else if (!m_Path.empty()) m_ExitLevels = 1;
		}
		const ed::NodeId opened = ed::GetDoubleClickedNode();
		if (opened && isGroup(opened.Get())) m_Enter = opened.Get();
	}

	void GroupNavigator::DrawBreadcrumb(ImDrawList& dl, const ImVec2& canvasMin, NodeGraph& root, const std::string& rootName,
		const std::function<void(NodeGraph&, ID)>& onSaveGroup) {
		if (m_Path.empty()) return;
		struct Step { std::string Text; int Exit; };      // Exit: levels to leave on click, -1 = save
		std::vector<Step> steps = { { rootName, static_cast<int>(m_Path.size()) } };
		NodeGraph* g = &root;
		NodeGraph* owner = &root;
		for (size_t i = 0; i < m_Path.size(); i++) {
			Node* n = g->FindNode(m_Path[i]);
			if (!n || !n->Subgraph) break;
			steps.push_back({ n->Title, static_cast<int>(m_Path.size() - 1 - i) });
			owner = g;
			g = n->Subgraph.get();
		}
		if (onSaveGroup) steps.push_back({ "Save group", -1 });
		const float h = ImGui::GetTextLineHeight() + 10.0f;
		float x = canvasMin.x + 8.0f;
		const float y = canvasMin.y + 8.0f;
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const bool usable = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
		for (const Step& s : steps) {
			const float w = ImGui::CalcTextSize(s.Text.c_str()).x + 18.0f;
			const bool here = s.Exit == 0;
			const bool hov = usable && !here && mouse.x >= x && mouse.x < x + w && mouse.y >= y && mouse.y < y + h;
			dl.AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), here ? IM_COL32(38, 96, 76, 240) : (hov ? IM_COL32(74, 84, 92, 245) : IM_COL32(44, 50, 56, 235)), 5.0f);
			dl.AddText(ImVec2(x + 9.0f, y + 5.0f), IM_COL32(232, 238, 240, 255), s.Text.c_str());
			if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				if (s.Exit > 0) m_ExitLevels = s.Exit;
				else onSaveGroup(*owner, m_Path.back());
			}
			x += w + 4.0f;
		}
		dl.AddText(ImVec2(x + 6.0f, y + 5.0f), IM_COL32(150, 158, 164, 255), "Tab: back");
	}

}
