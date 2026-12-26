#pragma once

/**
 * @file SoftColliders.h
 * @brief What a soft body touches in the Bullet world, for one step. Finding them is Cloth::Gather's.
 */

#include "Physics/SoftBody/SoftBodySolver.h"
#include "Scene/Systems/Cloth/ClothColliders.h"

#include <memory>
#include <vector>

namespace Lunex {

	// One for each shape of `objects` that points inside `min`..`max` may touch
	struct SoftColliderSet {
		std::vector<Cloth::Collider> Shapes;                    // (what the others look at)
		std::vector<std::unique_ptr<SoftCollider>> Colliders;   // Rigid is not set
		std::vector<const btCollisionObject*> Objects;          // of each
	};
	SoftColliderSet GatherSoftColliders(const std::vector<btCollisionObject*>& objects, const glm::vec3& min, const glm::vec3& max, float thickness);

}
