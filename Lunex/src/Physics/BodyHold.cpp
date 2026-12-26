#include "stpch.h"
#include "BodyHold.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Lunex {

	namespace {
		constexpr float kFollow = 0.3f;        // share of the way to the target that it wants to do in a substep
		constexpr float kMaxSpeed = 25.0f;     // m/s the hand moves at
		constexpr float kCalm = 6.0f;          // 1/s: what hangs stops swinging
		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }

		// Of the body and of all that is joined to it
		float JoinedMass(btDiscreteDynamicsWorld& world, btRigidBody& body) {
			std::vector<const btRigidBody*> found{ &body };
			for (size_t i = 0; i < found.size(); i++)
				for (int c = 0; c < world.getNumConstraints(); c++) {
					const btTypedConstraint* joint = world.getConstraint(c);
					const btRigidBody *a = &joint->getRigidBodyA(), *b = &joint->getRigidBodyB();
					const btRigidBody* other = a == found[i] ? b : b == found[i] ? a : nullptr;
					if (other && other->getInvMass() > 0.0f && std::find(found.begin(), found.end(), other) == found.end()) found.push_back(other);
				}
			float mass = 0.0f;
			for (const btRigidBody* b : found) mass += b->getInvMass() > 0.0f ? 1.0f / b->getInvMass() : 0.0f;
			return mass;
		}
	}

	// ========================================================================
	// BY A POINT
	// ========================================================================

	void BodyPull::Take(btDiscreteDynamicsWorld& world, btRigidBody& body, const glm::vec3& point) {
		const btVector3 local = body.getCenterOfMassTransform().inverse() * Bt(point);
		m_Body = &body;
		m_Owner = body.getUserPointer();
		m_Local = Glm(local);
		m_At = Target = point;
		Spin = glm::vec3(0.0f);
		m_Mass = JoinedMass(world, body);
		m_Joint = std::make_unique<btPoint2PointConstraint>(body, local);
		m_Joint->setParam(BT_CONSTRAINT_ERP, kFollow);
		m_Joined = false;
	}

	void BodyPull::Drop() {
		m_Joint.reset();
		m_Body = nullptr;
		m_Joined = false;
	}

	bool BodyPull::Begin(btDiscreteDynamicsWorld& world, float dt) {
		if (!m_Body) return false;
		const btCollisionObjectArray& all = world.getCollisionObjectArray();
		bool here = false;
		for (int i = 0; i < all.size() && !here; i++) here = all[i] == m_Body;
		if (!here || m_Body->getUserPointer() != m_Owner || m_Body->isStaticOrKinematicObject() || !(dt > 0.0f)) { Drop(); return false; }

		m_Body->activate(true);
		const float calm = 1.0f - std::exp(-kCalm * dt);
		m_Body->setAngularVelocity(m_Body->getAngularVelocity().lerp(Bt(Spin), glm::length(Spin) > 0.0f ? 1.0f : calm));

		m_At = Glm(m_Body->getCenterOfMassTransform() * Bt(m_Local));
		glm::vec3 way = Target - m_At;
		const float far_ = glm::length(way), most = kMaxSpeed * dt / kFollow;
		if (far_ > most) way *= most / far_;
		m_Joint->setPivotB(Bt(m_At + way));
		m_Joint->m_setting.m_impulseClamp = m_Mass * Strength * dt;
		world.addConstraint(m_Joint.get());
		m_Joined = true;
		return true;
	}

	void BodyPull::End(btDiscreteDynamicsWorld& world) {
		if (!m_Joined) return;
		world.removeConstraint(m_Joint.get());
		m_Joined = false;
		m_At = Glm(m_Body->getCenterOfMassTransform() * Bt(m_Local));
	}

	// ========================================================================
	// WHERE IT IS TOLD
	// ========================================================================

	namespace {
		// (out and in again: the pairs it can make depend on what it is)
		template<typename Change>
		void Renew(btDiscreteDynamicsWorld& world, btRigidBody& body, const Change& change) {
			const btBroadphaseProxy* proxy = body.getBroadphaseProxy();
			const int group = proxy ? proxy->m_collisionFilterGroup : 1, mask = proxy ? proxy->m_collisionFilterMask : -1;
			world.removeRigidBody(&body);
			change();
			world.addRigidBody(&body, group, mask);
		}
		void Still(btRigidBody& body) {
			const btVector3 zero(0, 0, 0);
			body.setLinearVelocity(zero);
			body.setAngularVelocity(zero);
			body.setInterpolationLinearVelocity(zero);
			body.setInterpolationAngularVelocity(zero);
			body.setInterpolationWorldTransform(body.getWorldTransform());
			body.clearForces();
		}
	}

	void CarriedBody::Take(btDiscreteDynamicsWorld& world, btRigidBody& body) {
		m_Body = &body;
		m_Flags = body.getCollisionFlags();
		m_Gravity = body.getGravity();
		m_Inertia = body.getLocalInertia();
		m_Mass = body.getInvMass() > 0.0f ? 1.0f / body.getInvMass() : 0.0f;
		Renew(world, body, [&] {
			Still(body);
			body.setMassProps(0.0f, btVector3(0, 0, 0));
			body.updateInertiaTensor();
			body.setCollisionFlags((m_Flags & ~btCollisionObject::CF_STATIC_OBJECT) | btCollisionObject::CF_KINEMATIC_OBJECT);
		});
		body.forceActivationState(DISABLE_DEACTIVATION);
	}

	void CarriedBody::Release(btDiscreteDynamicsWorld& world) {
		if (!m_Body) return;
		btRigidBody& body = *m_Body;
		Renew(world, body, [&] {
			body.setMassProps(m_Mass, m_Inertia);
			body.setCollisionFlags(m_Flags);
			body.updateInertiaTensor();
			Still(body);
		});
		if (m_Mass > 0.0f) body.setGravity(m_Gravity);
		body.forceActivationState(m_Flags & btCollisionObject::CF_KINEMATIC_OBJECT ? DISABLE_DEACTIVATION : m_Mass > 0.0f ? ACTIVE_TAG : ISLAND_SLEEPING);
		body.setDeactivationTime(0.0f);
		m_Body = nullptr;
	}

}
