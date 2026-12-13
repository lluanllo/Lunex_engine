#pragma once

/**
 * @file BoxSelectTool.h
 * @brief Selection rectangle drawn above the nodes (imgui-node-editor selects, but draws
 * its own rectangle under them, so that one is transparent).
 */

#include "UI/Graph/Canvas/CanvasTool.h"

namespace Lunex::UI {

	class BoxSelectTool final : public CanvasTool {
	public:
		void Update(Graph::NodeGraph& graph, CanvasState& state, bool& changed) override;
		void DrawOverlay(ImDrawList& drawList) const override;

	private:
		ImVec2 m_Start{ 0, 0 };                     // canvas space
		bool m_Visible = false;
		ImVec2 m_ScreenA{ 0, 0 }, m_ScreenB{ 0, 0 };
	};

}
