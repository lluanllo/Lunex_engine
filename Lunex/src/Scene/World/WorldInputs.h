#pragma once

/**
 * @file WorldInputs.h
 * @brief Reads the inputs of the World nodes that are plain values (World.cpp, WorldDay.cpp).
 */

#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"
#include "Graph/NodeGraph.h"

namespace Lunex::WorldInputs {

	using Graph::Node;
	using Graph::Pin;

	inline bool IsRGB(const Node* node) {
		return node && (node->TypeName == WorldNodes::RGB || node->TypeName == MaterialGraph::RGBNode);
	}

	// A color input: its own value, or the RGB node plugged into it
	inline glm::vec3 ColorOf(const Graph::NodeGraph& graph, const Node& node, const char* name, const glm::vec3& fallback) {
		const Pin* pin = node.FindInput(name);
		if (!pin) return fallback;
		const Node* source = graph.GetSource(pin->PinID).first;
		return IsRGB(source) ? glm::vec3(source->Value) : glm::vec3(pin->DefaultValue);
	}

	inline bool Linked(const Graph::NodeGraph& graph, const Node& node, const char* name) {
		const Pin* pin = node.FindInput(name);
		return pin && graph.GetSource(pin->PinID).first;
	}

	inline float FloatOf(const Node& node, const char* name, float fallback) {
		const Pin* pin = node.FindInput(name);
		return pin ? pin->DefaultValue.x : fallback;
	}
}
