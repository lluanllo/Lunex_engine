#pragma once

/**
 * @file AddNodeMenu.h
 * @brief Add menu of the node canvas (Shift+A, right click on the background, or a link
 * released on empty space): categories in registration order and a search field.
 * A node added from a dragged link gets connected to it.
 */

#include "UI/Graph/NodeGraphConfig.h"

#include <imgui.h>

#include <string>

namespace Lunex::UI {

	class AddNodeMenu {
	public:
		// Opens at `position` (canvas space); the new node gets connected to `pin` (0 = none)
		void Open(const ImVec2& position, Graph::ID pin = 0);
		// Inside ed::Suspend. `canvasMouse` goes to the extra entries. Returns true when nodes were added
		bool Draw(Graph::NodeGraph& graph, const NodeGraphConfig& config, const ImVec2& canvasMouse);

	private:
		bool DrawEntries(Graph::NodeGraph& graph, const NodeGraphConfig& config);
		bool Spawn(Graph::NodeGraph& graph, const std::string& typeName);

		bool m_Open = false;
		ImVec2 m_SpawnPos{ 0, 0 };
		char m_Search[64] = {};
		Graph::ID m_PendingPin = 0;
	};

}
