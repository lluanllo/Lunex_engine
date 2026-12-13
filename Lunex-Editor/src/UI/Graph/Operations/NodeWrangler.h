#pragma once

/**
 * @file NodeWrangler.h
 * @brief Edits of a node graph the canvas offers (Blender's Node Wrangler and friends).
 *
 * Pure graph operations: no ImGui and no imgui-node-editor, the canvas calls them and
 * keeps its own view (positions, selection) in step.
 */

#include "Graph/NodeGraph.h"

#include <glm/glm.hpp>

#include <vector>

namespace Lunex::UI::NodeWrangler {

	// Type info of a node (nullptr for unknown types)
	inline const Graph::NodeTypeInfo* InfoOf(const Graph::NodeGraph& graph, const Graph::Node& node) {
		return graph.GetTypeInfo(node.TypeName);
	}
	// Visibility rule of the node type (Math shows one or two inputs...)
	inline bool IsPinVisible(const Graph::NodeTypeInfo* info, const Graph::Node& node, const Graph::Pin& pin) {
		return !(info && info->PinVisible) || info->PinVisible(node, pin);
	}

	// F / Shift+F: link each node to the next one, left to right (keepOrder: in the given order).
	// replace: also into inputs that already have a link
	bool MakeLinks(Graph::NodeGraph& graph, std::vector<Graph::ID> nodes, bool replace, bool keepOrder = false);
	// Ctrl+X: remove the node and connect its upstream source to its downstream targets
	bool Dissolve(Graph::NodeGraph& graph, Graph::ID node);
	// Alt+S: swap the sources of the first two linked inputs
	bool SwapInputs(Graph::NodeGraph& graph, Graph::ID node);
	// Ctrl+H: hide / show the sockets without links
	bool ToggleHideUnused(Graph::NodeGraph& graph, Graph::ID node);

	// True when no link enters or leaves the node
	bool HasNoLinks(const Graph::NodeGraph& graph, Graph::ID node);
	// Put the node in the middle of the link (first compatible input and output, exact type first)
	bool InsertOnLink(Graph::NodeGraph& graph, Graph::ID link, Graph::ID node);
	// Connect `pin` to the first compatible socket of the node (exact type first)
	bool ConnectToNode(Graph::NodeGraph& graph, Graph::ID pin, Graph::ID node);
	// One reroute at `position` fed by `from` and feeding every pin of `to`. Returns its node (0 = failed)
	Graph::ID AddReroute(Graph::NodeGraph& graph, Graph::ID from, const std::vector<Graph::ID>& to, const glm::vec2& position);

}
