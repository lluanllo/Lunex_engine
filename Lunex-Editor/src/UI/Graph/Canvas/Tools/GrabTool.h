#pragma once

/**
 * @file GrabTool.h
 * @brief G: move the selected nodes (or the hovered one, e.g. a reroute) with the mouse.
 * LMB / Enter confirms, RMB / Esc puts them back.
 */

#include "UI/Graph/Canvas/CanvasTool.h"

#include <utility>
#include <vector>

namespace Lunex::UI {

	class GrabTool final : public CanvasTool {
	public:
		void Update(Graph::NodeGraph& graph, CanvasState& state, bool& changed) override;

	private:
		void TryStart(CanvasState& state);

		ImVec2 m_Start{ 0, 0 };
		std::vector<std::pair<Graph::ID, ImVec2>> m_Nodes;   // node, position before the grab
	};

}
