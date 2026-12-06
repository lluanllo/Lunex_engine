#pragma once

/**
 * @file GeometryEvaluator.h
 * @brief Runs a geometry node graph: from the Group Output back, each node once, groups as nested
 * graphs. The graph's own interface (Group Input sockets) are the parameters an entity sets, like
 * the inputs of Blender's Geometry Nodes modifier.
 */

#include "Geometry/Fields/Field.h"
#include "Graph/NodeGraph.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Lunex::GeometryNodes {

	// What flows through a socket: a field (every number socket, constants too), a geometry, or text
	// (strings, material paths)
	struct SocketValue {
		Geo::FieldPtr Field;
		Geo::GeometrySet Geometry;
		std::string Text;
	};

	struct EvaluationSettings {
		float Time = 0.0f;                                  // Scene Time, seconds
		std::map<std::string, SocketValue> Inputs;          // root Group Input sockets by name (missing: their default)
		// Geometry of another entity, by name (Object Info); null = not available
		std::function<bool(const std::string& entity, Geo::GeometrySet& geometry, glm::mat4& transform)> ObjectGeometry;
	};

	struct NodeMessage {
		Graph::ID Node = 0;
		std::string Text;
	};

	struct EvaluationResult {
		Geo::GeometrySet Geometry;
		std::vector<NodeMessage> Errors;
		bool UsesTime = false;   // evaluated again when the time changes
	};

	EvaluationResult Evaluate(const Graph::NodeGraph& graph, const EvaluationSettings& settings);

	// The value of an unlinked input (its default)
	SocketValue DefaultValue(const Graph::Pin& pin);

	// The geometry graph every new asset starts with: Group Input (Geometry) -> Group Output (Geometry)
	void InitializeGraph(Graph::NodeGraph& graph);

}
