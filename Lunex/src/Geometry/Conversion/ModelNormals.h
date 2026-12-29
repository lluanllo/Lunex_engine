#pragma once

/**
 * @file ModelNormals.h
 * @brief Normals of a mesh of the geometry nodes, corner by corner, and how the ones of an imported model go through
 * the nodes: "normal_group" and "normal_offset" (GeoMesh.h). Plain CPU work, any thread.
 */

#include "Geometry/Data/GeoMesh.h"

namespace Lunex::Geo::ModelNormals {

	// `smooth`: of each face. Flat faces have their own normal; the smooth ones average those of the smooth faces
	// around the point (by area), unless the mesh keeps the normals of a model
	std::vector<glm::vec3> Corners(const GeoMesh& mesh, const std::vector<uint8_t>& smooth);

	// Keeps `imported` (of length 1, one per corner) in the mesh: only what differs from the average is stored
	void Keep(GeoMesh& mesh, const std::vector<glm::vec3>& imported, const std::vector<uint8_t>& smooth);

}
