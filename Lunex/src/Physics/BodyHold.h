#pragma once

/**
 * @file BodyHold.h
 * @brief A hand on a rigid body (no scene): BodyPull holds it by a point with a limited force, so it hangs, bumps into
 * things and can be thrown; CarriedBody takes it exactly where it is told, pushing what it meets.
 */

#include "Physics/BulletPhysics.h"

#include <glm/glm.hpp>

#include <memory>

namespace Lunex {

	class BodyPull {
	public:
		void Take(btDiscreteDynamicsWorld& world, btRigidBody& body, const glm::vec3& point);
		void Drop();
		bool IsHolding() const { return m_Body != nullptr; }

		// Around each substep: the joint is in the world only between the two, so a body that goes away takes nothing of
		// it along. False: the body is not there any more, or nothing can move it, and it has been dropped
		bool Begin(btDiscreteDynamicsWorld& world, float dt);
		void End(btDiscreteDynamicsWorld& world);

		glm::vec3 Target{ 0.0f };       // where the point has to go
		glm::vec3 Spin{ 0.0f };         // radians per second it should turn at
		float Strength = 150.0f;        // the most it can pull, m/s2 on all that hangs from it

		const glm::vec3& At() const { return m_At; }          // where the point is
		float Mass() const { return m_Mass; }                 // kg, with what is joined to it

	private:
		btRigidBody* m_Body = nullptr;
		void* m_Owner = nullptr;        // of the body: another one could be made in the same memory
		std::unique_ptr<btPoint2PointConstraint> m_Joint;
		glm::vec3 m_Local{ 0.0f }, m_At{ 0.0f };
		float m_Mass = 0.0f;
		bool m_Joined = false;
	};

	class CarriedBody {
	public:
		// From now on its transform is an order (it becomes kinematic, whatever it was)
		void Take(btDiscreteDynamicsWorld& world, btRigidBody& body);
		// What it was, and still
		void Release(btDiscreteDynamicsWorld& world);
		const btRigidBody* Body() const { return m_Body; }

	private:
		btRigidBody* m_Body = nullptr;
		btVector3 m_Gravity{ 0, 0, 0 }, m_Inertia{ 0, 0, 0 };
		btScalar m_Mass = 0.0f;
		int m_Flags = 0;
	};

}
