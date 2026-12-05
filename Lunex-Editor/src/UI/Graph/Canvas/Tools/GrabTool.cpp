#include "stpch.h"
#include "GrabTool.h"

#include <imgui_node_editor.h>

#include <algorithm>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	void GrabTool::TryStart(CanvasState& state) {
		const ImGuiIO& io = ImGui::GetIO();
		if (state.Grabbing || io.WantTextInput || !state.Hovered) return;
		if (io.KeyCtrl || io.KeyShift || io.KeyAlt || !ImGui::IsKeyPressed(ImGuiKey_G, false)) return;

		// The selection, unless the mouse is over another node (whose body may be all socket)
		const ed::NodeId hovered = ed::GetHoveredNode();
		const auto& selected = state.Selection;
		const bool hoveredSelected = hovered && std::find(selected.begin(), selected.end(), hovered.Get()) != selected.end();
		std::vector<ID> grab;
		if (!selected.empty() && (!hovered || hoveredSelected)) grab = selected;
		else if (hovered) grab.push_back(hovered.Get());
		if (grab.empty()) return;

		state.Grabbing = true;
		m_Start = state.Mouse;
		m_Nodes.clear();
		for (ID id : grab) m_Nodes.push_back({ id, ed::GetNodePosition(ed::NodeId(id)) });
	}

	void GrabTool::Update(NodeGraph& graph, CanvasState& state, bool& changed) {
		TryStart(state);
		if (state.SwallowClick && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) state.SwallowClick = false;
		if (!state.Grabbing) return;

		const ImVec2 delta(state.Mouse.x - m_Start.x, state.Mouse.y - m_Start.y);
		const bool cancel = ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
		const bool confirm = !cancel && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
			ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
		for (const auto& [id, start] : m_Nodes) {
			if (!graph.FindNode(id)) continue;
			ed::SetNodePosition(ed::NodeId(id), cancel ? start : ImVec2(start.x + delta.x, start.y + delta.y));
		}
		if (cancel || confirm) {
			if (confirm && (delta.x != 0.0f || delta.y != 0.0f)) changed = true;
			state.Grabbing = false;
			m_Nodes.clear();
			state.SwallowClick = true;
			state.SuppressContextMenu = true;   // the right click that cancelled
		}
	}

}
