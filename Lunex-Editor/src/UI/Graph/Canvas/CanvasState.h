#pragma once

/**
 * @file CanvasState.h
 * @brief What the pieces of a node canvas share during a frame: where the sockets are,
 * which tool owns the mouse, the selection, and the popup request.
 *
 * Every piece keeps its own data; only what another piece has to read lives here.
 */

#include "Graph/NodeGraph.h"

#include <imgui.h>

#include <functional>
#include <unordered_map>
#include <vector>

namespace Lunex::UI {

	struct CanvasState {
		// Socket centers in canvas space, written while the nodes are drawn
		std::unordered_map<Graph::ID, ImVec2> SocketPos;
		// Mouse in canvas space (read inside ed::Begin / End) and whether the canvas is hovered
		ImVec2 Mouse{ 0, 0 };
		bool Hovered = false;
		// Selected nodes of this frame
		std::vector<Graph::ID> Selection;

		// Tools that own the mouse (a tool does not start while another one runs)
		bool CreatingLink = false;          // a link is being dragged out of a socket
		bool Grabbing = false;              // G
		bool BoxSelecting = false;
		bool Stroking = false;              // knife / reroute stroke
		Graph::ID ResizeNode = 0;           // node whose side edge is being dragged

		bool SuppressContextMenu = false;   // a tool used the right button: no menu this frame
		bool SwallowClick = false;          // the click that ended a grab starts nothing else
		bool PositionsDirty = true;         // push the node positions of the graph into the canvas

		// Popup at the mouse (popups can't be opened from inside the canvas directly)
		std::function<bool(Graph::NodeGraph&)> PopupContent;
		bool OpenPopup = false;
		void RequestPopup(std::function<bool(Graph::NodeGraph&)> content) {
			PopupContent = std::move(content);
			OpenPopup = true;
		}

		// Curve of a link between the sockets drawn this frame (empty if one is not visible)
		void LinkCurve(const Graph::Link& link, std::vector<ImVec2>& points, int segments = 24) const;
	};

}
