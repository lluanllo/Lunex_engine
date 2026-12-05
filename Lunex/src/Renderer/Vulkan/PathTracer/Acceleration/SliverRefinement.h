#pragma once

/**
 * @file SliverRefinement.h
 * @brief Seam-exact sliver refinement: long thin triangles across the axes are cut so that their
 * boxes in the BVH stop being full of nothing. The surface stays the same.
 */

#include <cstdint>
#include <vector>

namespace Lunex {

	class Mesh;
	struct Vertex;

	namespace PathTrace {
		// Refined vertices and indices of the mesh; false when nothing was worth cutting
		bool RefineSlivers(const Mesh& mesh, std::vector<Vertex>& vertices, std::vector<uint32_t>& indices);
	}

}
