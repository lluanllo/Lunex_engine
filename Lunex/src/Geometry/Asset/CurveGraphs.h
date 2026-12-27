#pragma once

/**
 * @file CurveGraphs.h
 * @brief Geometry node graphs that make something along the curve of the entity: a road, a fence, a pipe... The curve is
 * drawn in the viewport and the rest follows it.
 */

#include "Graph/NodeGraph.h"

#include <functional>
#include <vector>

namespace Lunex::GeometryNodes {

	struct CurveGraph {
		const char* Name;
		const char* Help;
		bool Burns;                                      // it feeds the Gas Domain around it
		// `onTerrain`: laid on the terrain that the input "Terrain" names. On a graph from InitializeGraph
		std::function<void(Graph::NodeGraph&, bool onTerrain)> Build;
	};

	const std::vector<CurveGraph>& CurveGraphs();

}
