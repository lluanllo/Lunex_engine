#pragma once

/**
 * @file VertexWeld.h
 * @brief Joins the vertices of an imported mesh that are the same one. Some files write one for each
 * corner of each triangle, with tangents that differ a little: the mesh takes more memory, and its
 * triangles, without neighbors, cannot be simplified from far away. Pure CPU.
 */

#include "ModelData.h"

namespace Lunex {

	// Joins vertices at the same place with the same normal, UVs, color, bones and shapes, and tangents
	// less than 45 degrees apart (the joined one has their mean). Triangles left without area by it go
	// away. True when something changed
	bool WeldVertices(ModelMeshData& mesh);

	// Triangles in the order that reuses most vertices, and vertices in the order they are read
	void OptimizeVertexOrder(ModelMeshData& mesh);

}
