#pragma once

/**
 * @file Steering.h
 * @brief How an AI moves and looks, whatever its entity is made of: a Character Controller 3D, a
 * dynamic body, or nothing (its transform is moved).
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <cstdint>

namespace Lunex {

	class Scene;

	namespace AI::Steering {

		glm::vec3 PositionOf(Scene& scene, Entity entity);
		// It stays on the ground: characters and dynamic bodies
		bool Walks(Entity entity);
		// From the entity to a point; without the height for what walks, or when `flat`
		float DistanceTo(Scene& scene, Entity self, const glm::vec3& point, bool flat);
		// One frame straight towards a point. Speed 0: the one of the character (3 m/s for the rest)
		void Move(Scene& scene, Entity self, const glm::vec3& to, float speed, bool flat, float dt);
		void Halt(Entity self);
		float OwnSpeed(Entity self);
		// Around its vertical axis. Returns the degrees that are left
		float TurnTo(Scene& scene, Entity self, const glm::vec3& point, float degreesPerSecond, float dt);

		struct Sight {
			glm::vec3 Eyes{ 0.0f, 0.5f, 0.0f };    // from the entity
			float Range = 10.0f;                   // 0: however far
			float Angle = 120.0f;                  // degrees, the whole cone
			uint32_t Blockers = 0xffffffffu;       // layers that hide things
		};
		// Is the target inside the cone with nothing solid in between?
		bool Sees(Scene& scene, Entity self, Entity target, const Sight& sight);

	}

}
