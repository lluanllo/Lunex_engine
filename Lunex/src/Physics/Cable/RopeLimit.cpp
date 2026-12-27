#include "stpch.h"
#include "RopeLimit.h"

namespace Lunex {

	float HoldWithRope(btRigidBody* a, const btVector3& pa, btRigidBody* b, const btVector3& pb, float length_, float dt, float most) {
		btVector3 way = pb - pa;
		const btScalar length = way.length();
		if ((!a && !b) || dt <= 0.0f || length <= length_ || length < btScalar(1e-5)) return 0.0f;
		way /= length;
		const btVector3 none(0, 0, 0);
		const btVector3 ra = a ? pa - a->getWorldTransform().getOrigin() : none, rb = b ? pb - b->getWorldTransform().getOrigin() : none;
		const btVector3 velocity = (b ? b->getVelocityInLocalPoint(rb) : none) - (a ? a->getVelocityInLocalPoint(ra) : none);
		const btScalar apart = velocity.dot(way) + btScalar(0.2) * (length - length_) / dt;
		const btScalar mass = (a ? a->computeImpulseDenominator(pa, way) : btScalar(0)) + (b ? b->computeImpulseDenominator(pb, way) : btScalar(0));
		if (apart <= 0 || mass <= 0) return 0.0f;
		const float impulse = static_cast<float>(apart / mass);
		if (most > 0.0f && impulse > most) return impulse;
		if (a) { a->activate(); a->applyImpulse(way * impulse, ra); }
		if (b) { b->activate(); b->applyImpulse(way * -impulse, rb); }
		return impulse;
	}

}
