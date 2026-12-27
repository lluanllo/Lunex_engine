#pragma once

/**
 * @file PhysicsGrab.h
 * @brief A hand in the physics world of a running scene: it takes what a ray meets (rigid bodies, pieces, ragdolls, soft
 * bodies, cloth and cables), pulls it towards a point until it is dropped, and gives blows. The editor's Simulate mode uses it.
 */

#include "Physics/BodyHold.h"
#include "Scene/Entity.h"
#include "Scene/Systems/PhysicsSystem3D.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	class Scene;

	class PhysicsGrab : private PhysicsTick {
	public:
		PhysicsGrab() = default;
		~PhysicsGrab() override { Drop(); }
		PhysicsGrab(const PhysicsGrab&) = delete;
		PhysicsGrab& operator=(const PhysicsGrab&) = delete;

		// What a ray meets first. `direction`: of length 1
		struct Hit {
			enum class Kind { Nothing, Body, Soft, Cloth, Cable } Is = Kind::Nothing;
			Entity Of;                       // empty: a body that belongs to nobody
			glm::vec3 Point{ 0.0f }, Normal{ 0.0f, 1.0f, 0.0f };
			float Distance = 0.0f;
			bool Moves = false;              // it can be taken
			btRigidBody* Body = nullptr;     // good until the next step
			float Along = 0.0f;              // Cable: the part of its length, 0 to 1
		};
		static Hit Look(Scene& scene, const glm::vec3& from, const glm::vec3& direction, float distance);

		// False: it is not something that moves
		bool Take(Scene& scene, const Hit& hit);
		void MoveTo(const glm::vec3& point);
		void SetSpin(const glm::vec3& radiansPerSecond);      // (rigid bodies)
		void Drop();

		bool IsHolding() const { return m_Kind == Hit::Kind::Body ? m_Pull.IsHolding() : m_Kind != Hit::Kind::Nothing; }
		Entity Held() const { return m_Held; }
		glm::vec3 At() const { return m_Kind == Hit::Kind::Body ? m_Pull.At() : m_At; }   // where it is held now
		float Mass() const { return m_Mass; }

		// An impulse (N s) on what was found, that makes nothing go faster than `speed` (m/s). What breaks, breaks. False:
		// nothing there feels it
		static bool Strike(Scene& scene, const Hit& hit, const glm::vec3& impulse, float speed = 30.0f);

	private:
		void BeforeStep(btDiscreteDynamicsWorld& world, float dt) override;
		void AfterStep(btDiscreteDynamicsWorld& world, float dt) override;
		void WorldClosing(btDiscreteDynamicsWorld& world) override { Drop(); }
		void PullSoft(float dt);

		Scene* m_Scene = nullptr;            // while something is held
		Hit::Kind m_Kind = Hit::Kind::Nothing;
		Entity m_Held;
		BodyPull m_Pull;
		glm::vec3 m_Target{ 0.0f }, m_At{ 0.0f };
		float m_Mass = 0.0f;
		std::vector<uint32_t> m_Points;      // of a soft body
		std::vector<glm::vec3> m_Change;
		glm::vec3 m_Offset{ 0.0f };          // from the middle of those to where it was taken
	};

}
