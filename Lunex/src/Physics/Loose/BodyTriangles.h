#pragma once

/**
 * @file BodyTriangles.h
 * @brief A collision shape as triangles, few of them: what is pressed on snow or sand (LooseGroundSystem).
 */

#include <glm/glm.hpp>

#include <vector>

class btCollisionShape;

namespace Lunex {

	// Three corners for each triangle, in the space of the shape. Round ones are cut into flat pieces
	std::vector<glm::vec3> TrianglesOf(const btCollisionShape& shape);

}
