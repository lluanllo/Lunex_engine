#pragma once

/**
 * @file CanvasTool.h
 * @brief A mouse tool of the node canvas (box select, knife, grab...).
 *
 * The canvas updates its tools in order every frame inside the node editor (canvas space),
 * then lets them draw above the nodes (screen space). A new tool is a new class: the canvas
 * does not change.
 */

#include "CanvasState.h"

#include <imgui.h>

namespace Lunex::UI {

	class CanvasTool {
	public:
		virtual ~CanvasTool() = default;

		// Inside ed::Begin / End. Set `changed` when the graph was edited
		virtual void Update(Graph::NodeGraph& graph, CanvasState& state, bool& changed) = 0;
		// After ed::End, above the nodes (screen space)
		virtual void DrawOverlay(ImDrawList& drawList) const { (void)drawList; }
		// Another graph is shown, or the same one was restored by undo
		virtual void Reset() {}
	};

}
