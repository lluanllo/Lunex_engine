#pragma once

/**
 * @file CastContact.h
 * @brief When what a moving shape touches is in its way.
 */

#include <glm/glm.hpp>

namespace Lunex::PhysicsQuery {

	// `normal`: of the surface, towards the shape. A wall it slides along, or moves away from, does not stop it
	inline bool Opposes(const glm::vec3& normal, const glm::vec3& direction) { return glm::dot(normal, direction) < -1e-3f; }

	// What it already touches where it starts. Deep inside something the normal says little: that always counts
	// (a blow that begins inside an enemy). `depth`: how far in; `size`: the smallest half side of the shape
	inline bool StopsAtStart(const glm::vec3& normal, const glm::vec3& direction, float depth, float size) {
		return Opposes(normal, direction) || depth > glm::max(size * 0.1f, 0.01f);
	}

}
