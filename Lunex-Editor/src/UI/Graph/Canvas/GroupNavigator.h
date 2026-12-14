#pragma once

/**
 * @file GroupNavigator.h
 * @brief Which node group the canvas is inside: the path of entered groups from the root
 * graph, Tab / double-click to enter and leave, and the breadcrumb over the canvas.
 */

#include "Graph/NodeGraph.h"

#include <imgui.h>

#include <functional>
#include <string>
#include <vector>

namespace Lunex::UI {

	class GroupNavigator {
	public:
		// Applied at the start of the next frame
		void RequestEnter(Graph::ID group) { m_Enter = group; }
		void RequestExit(int levels = 1) { m_ExitLevels = levels; }
		// Immediate
		void Push(Graph::ID group) { m_Path.push_back(group); }
		void ExitAll() { m_Path.clear(); }

		bool IsInside() const { return !m_Path.empty(); }
		Graph::ID Current() const { return m_Path.empty() ? 0 : m_Path.back(); }   // node whose graph is shown
		// Applies the requests. True when the canvas moved to another level
		bool ApplyRequests(Graph::NodeGraph& root);
		// The graph being edited: the root, or the subgraph of the entered group
		Graph::NodeGraph& Resolve(Graph::NodeGraph& root);

		// Tab opens the group under the mouse or the selected one, else goes back out;
		// double-click opens a group. Inside ed::Begin / End
		void HandleInput(Graph::NodeGraph& current, const std::vector<Graph::ID>& selection);
		// Path of the groups in the top left corner of the canvas: click a step to go back to it
		void DrawBreadcrumb(ImDrawList& drawList, const ImVec2& canvasMin, Graph::NodeGraph& root, const std::string& rootName,
			const std::function<void(Graph::NodeGraph&, Graph::ID)>& onSaveGroup);

	private:
		std::vector<Graph::ID> m_Path;       // group nodes entered, from the root
		Graph::ID m_Enter = 0;
		int m_ExitLevels = 0;
	};

}
