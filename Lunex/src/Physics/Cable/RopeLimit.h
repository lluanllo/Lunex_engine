#pragma once

/**
 * @file RopeLimit.h
 * @brief A rope between two bodies, or a body and a place of the world: they go no farther than its length.
 */

#include "Physics/BulletPhysics.h"

namespace Lunex {

	// Before a step of `dt`. `a`, `b`: null, that end stays where it is. Gives the impulse (N s) that held them, 0 when the
	// rope hangs; with more than `most` (when it is over 0) nothing is done to them: the rope breaks
	float HoldWithRope(btRigidBody* a, const btVector3& pa, btRigidBody* b, const btVector3& pb, float length, float dt, float most = 0.0f);

}
