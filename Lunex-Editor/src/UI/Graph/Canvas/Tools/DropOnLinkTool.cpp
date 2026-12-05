#include "stpch.h"
#include "DropOnLinkTool.h"

#include "UI/Graph/Operations/NodeWrangler.h"

#include <imgui_node_editor.h>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	void DropOnLinkTool::Update(NodeGraph& graph, CanvasState& state, bool& changed) {
		m_Screen.clear();
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m_PressNode = (state.Hovered && ed::GetHoveredNode()) ? ed::GetHoveredNode().Get() : 0;

		if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
			if (m_PressNode && m_Link) {
				ID target = 0;
				for (const auto& l : graph.GetLinks()) if (l.LinkID == m_Link) { target = l.ToPin; break; }
				if (target && NodeWrangler::InsertOnLink(graph, m_Link, m_PressNode)) {
					changed = true;
					MakeRoom(graph, m_PressNode, target);
				}
			}
			m_PressNode = 0;
			m_Link = 0;
		}
		else if (m_PressNode && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f) && !ImGui::GetIO().KeyAlt) {
			m_Link = NodeWrangler::HasNoLinks(graph, m_PressNode) ? FindLinkUnderNode(graph, state, m_PressNode) : 0;
		}
	}

	ID DropOnLinkTool::FindLinkUnderNode(const NodeGraph& graph, const CanvasState& state, ID node) {
		const ImVec2 pos = ed::GetNodePosition(ed::NodeId(node));
		const ImVec2 size = ed::GetNodeSize(ed::NodeId(node));
		std::vector<ImVec2> curve;
		for (const auto& l : graph.GetLinks()) {
			state.LinkCurve(l, curve);
			bool inside = false;
			for (const auto& p : curve)
				if (p.x > pos.x && p.x < pos.x + size.x && p.y > pos.y && p.y < pos.y + size.y) { inside = true; break; }
			if (!inside) continue;
			for (const auto& p : curve) m_Screen.push_back(ed::CanvasToScreen(p));
			return l.LinkID;
		}
		return 0;
	}

	void DropOnLinkTool::MakeRoom(NodeGraph& graph, ID inserted, ID targetPin) {
		// Push the nodes from the link target to the right, past the inserted node
		const ImVec2 npos = ed::GetNodePosition(ed::NodeId(inserted));
		const ImVec2 nsize = ed::GetNodeSize(ed::NodeId(inserted));
		const Node* target = graph.FindPinOwner(targetPin);
		if (!target) return;
		const float push = (npos.x + nsize.x + 40.0f) - target->Position.x;
		if (push <= 0.0f) return;
		const float fromX = target->Position.x - 1.0f;
		for (auto& other : graph.GetNodes()) {
			if (other.NodeID == inserted || other.Position.x < fromX) continue;
			other.Position.x += push;
			ed::SetNodePosition(ed::NodeId(other.NodeID), ImVec2(other.Position.x, other.Position.y));
		}
	}

	void DropOnLinkTool::DrawOverlay(ImDrawList& dl) const {
		if (m_Screen.size() >= 2) dl.AddPolyline(m_Screen.data(), static_cast<int>(m_Screen.size()), IM_COL32(255, 255, 255, 220), 0, 4.0f);
	}

}
