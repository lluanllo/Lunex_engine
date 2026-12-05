#include "stpch.h"
#include "BoxSelectTool.h"

#include <imgui_node_editor.h>

#include <algorithm>

namespace ed = ax::NodeEditor;

namespace Lunex::UI {

	void BoxSelectTool::Update(Graph::NodeGraph& graph, CanvasState& state, bool& changed) {
		(void)graph; (void)changed;
		const bool onEmpty = !ed::GetHoveredNode() && !ed::GetHoveredPin() && !ed::GetHoveredLink();
		if (state.Hovered && onEmpty && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyAlt &&
			!state.CreatingLink && !state.Grabbing && !state.SwallowClick) {
			state.BoxSelecting = true;
			m_Start = state.Mouse;
		}
		if (state.BoxSelecting) {
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || state.CreatingLink) state.BoxSelecting = false;
			else { m_ScreenA = ed::CanvasToScreen(m_Start); m_ScreenB = ed::CanvasToScreen(state.Mouse); }
		}
		m_Visible = state.BoxSelecting;
	}

	void BoxSelectTool::DrawOverlay(ImDrawList& dl) const {
		if (!m_Visible) return;
		const ImVec2 a(std::min(m_ScreenA.x, m_ScreenB.x), std::min(m_ScreenA.y, m_ScreenB.y));
		const ImVec2 b(std::max(m_ScreenA.x, m_ScreenB.x), std::max(m_ScreenA.y, m_ScreenB.y));
		dl.AddRectFilled(a, b, IM_COL32(255, 160, 50, 28));
		dl.AddRect(a, b, IM_COL32(255, 160, 50, 200), 0.0f, 0, 1.0f);
	}

}
