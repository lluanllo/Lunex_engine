#pragma once

/**
 * @file DropOnLinkTool.h
 * @brief A node without links dragged over a link gets inserted in it on release, and the
 * nodes on the right move to make room (Blender auto-offset).
 */

#include "UI/Graph/Canvas/CanvasTool.h"

#include <vector>

namespace Lunex::UI {

	class DropOnLinkTool final : public CanvasTool {
	public:
		void Update(Graph::NodeGraph& graph, CanvasState& state, bool& changed) override;
		void DrawOverlay(ImDrawList& drawList) const override;
		void Reset() override { m_Link = 0; }

	private:
		Graph::ID FindLinkUnderNode(const Graph::NodeGraph& graph, const CanvasState& state, Graph::ID node);
		void MakeRoom(Graph::NodeGraph& graph, Graph::ID inserted, Graph::ID targetPin);

		Graph::ID m_PressNode = 0;           // node under the mouse when the left button went down
		Graph::ID m_Link = 0;                // link highlighted to receive it
		std::vector<ImVec2> m_Screen;        // that link, this frame
	};

}
