#include "stpch.h"
#include "LazyConnectTool.h"

#include "UI/Graph/Operations/NodeWrangler.h"

#include <imgui_node_editor.h>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	using namespace Graph;

	void LazyConnectTool::Update(NodeGraph& graph, CanvasState& state, bool& changed) {
		m_Screen.clear();
		if (ImGui::GetIO().WantTextInput || !state.Hovered) return;

		if (ImGui::GetIO().KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
			const ed::NodeId hovered = ed::GetHoveredNode();
			m_From = hovered ? hovered.Get() : 0;
		}
		if (!m_From) return;

		if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
			const ImVec2 a = ed::GetNodePosition(ed::NodeId(m_From));
			const ImVec2 size = ed::GetNodeSize(ed::NodeId(m_From));
			const ImVec2 from(a.x + size.x, a.y + size.y * 0.5f);
			m_Screen = { ed::CanvasToScreen(from), ed::CanvasToScreen(state.Mouse) };
			return;
		}
		const ed::NodeId target = ed::GetHoveredNode();
		if (target && target.Get() != m_From) {
			if (NodeWrangler::MakeLinks(graph, { m_From, target.Get() }, false, true)) changed = true;
		}
		m_From = 0;
		state.SuppressContextMenu = true;
	}

	void LazyConnectTool::DrawOverlay(ImDrawList& dl) const {
		if (m_Screen.size() != 2) return;
		dl.AddLine(m_Screen[0], m_Screen[1], IM_COL32(255, 200, 80, 230), 2.0f);
		dl.AddCircleFilled(m_Screen[1], 4.0f, IM_COL32(255, 200, 80, 230));
	}

}
