#pragma once

/**
 * @file PhysicsExplosion.h
 * @brief A push outwards from a point: rigid bodies, ragdolls, objects that break and the ground (Craters of a terrain). One function for scripts,
 * blueprints and the gas explosions.
 */

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;

	namespace PhysicsExplosion {
		// `force`: the impulse (N s) a body takes at the center, less with the distance until `radius`. An object that
		// breaks takes it for each square metre of its pieces. `upwards` lifts what it throws. How many bodies it moved
		int Push(Scene& scene, const glm::vec3& center, float radius, float force, float upwards = 0.0f);
	}

}
