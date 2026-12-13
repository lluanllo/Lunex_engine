#include "stpch.h"
#include "CanvasState.h"

#include "UI/Graph/Operations/LinkGeometry.h"

#include <imgui_node_editor.h>

namespace Lunex::UI {

	void CanvasState::LinkCurve(const Graph::Link& link, std::vector<ImVec2>& points, int segments) const {
		points.clear();
		auto a = SocketPos.find(link.FromPin), b = SocketPos.find(link.ToPin);
		if (a == SocketPos.end() || b == SocketPos.end()) return;
		LinkGeometry::Curve(a->second, b->second, ax::NodeEditor::GetStyle().LinkStrength, points, segments);
	}

}
