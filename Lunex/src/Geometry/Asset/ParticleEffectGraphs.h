#pragma once

/**
 * @file ParticleEffectGraphs.h
 * @brief Geometry node graphs that make particles, to start an effect from: each one shows how some of the nodes are used.
 */

#include "Graph/NodeGraph.h"

#include <functional>
#include <vector>

namespace Lunex::GeometryNodes {

	struct ParticleEffectGraph {
		const char* Name;
		const char* Help;
		bool OnMesh;                                     // born from the mesh of the entity
		std::function<void(Graph::NodeGraph&)> Build;    // on a graph from InitializeGraph
	};

	const std::vector<ParticleEffectGraph>& ParticleEffectGraphs();

}
