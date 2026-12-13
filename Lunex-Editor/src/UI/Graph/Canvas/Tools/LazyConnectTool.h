#pragma once

/**
 * @file LazyConnectTool.h
 * @brief Alt + right drag from one node to another links them (Node Wrangler lazy connect).
 */

#include "UI/Graph/Canvas/CanvasTool.h"

#include <vector>

namespace Lunex::UI {

	class LazyConnectTool final : public CanvasTool {
	public:
		void Update(Graph::NodeGraph& graph, CanvasState& state, bool& changed) override;
		void DrawOverlay(ImDrawList& drawList) const override;

	private:
		Graph::ID m_From = 0;
		std::vector<ImVec2> m_Screen;        // from the node to the mouse, this frame
	};

}
