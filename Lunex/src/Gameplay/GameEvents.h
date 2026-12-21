#pragma once

/**
 * @file GameEvents.h
 * @brief What happens to an entity, for its scripts and its blueprint: it touched something, it
 * was used, or another one sent it a message.
 *
 * Blueprints run theirs at once. C++ scripts live in their own DLL: they read what is waiting for
 * their entity before each Update (Script::OnEvent, OnCollisionEnter, OnInteract...), so an event waits
 * here for a frame or two.
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace Lunex {

	class Scene;

	struct GameEvent {
		// (the numbers are the ones of GameplayEvent::Kind of the scripts)
		enum class Kind { Message = 0, CollisionEnter, CollisionExit, TriggerEnter, TriggerExit, Interact, InteractFocus, InteractUnfocus, TaskStart, TaskStop, SequenceEnd, Perceived, Forgotten,
			NetworkMessage, PlayerJoined, PlayerLeft, NetworkStatus, PlayerUpdated };   // network: Value.x the value or the player (0: the session), Value.y the sender
		Kind What = Kind::Message;
		std::string Name, Text;       // Message; Name: of a Script Task of a behavior tree, of a sequence, the sense (Sight, Hearing)
		glm::vec4 Value{ 0.0f };
		Entity Other;                 // what it touched, who used it, who sent it
		glm::vec3 Point{ 0.0f }, Normal{ 0.0f };
	};

	namespace GameEvents {

		// To the scripts and the blueprint of an entity
		void Send(Scene& scene, Entity target, const GameEvent& event);
		// To every entity with a script or a blueprint
		void Broadcast(Scene& scene, const GameEvent& event);

		// Only to its C++ scripts
		void Queue(Entity target, const GameEvent& event);
		// The first event for `target` after `cursor` (0: from the oldest), which moves on to it
		const GameEvent* Next(Entity target, uint64_t& cursor);

		void NewFrame();
		void Clear();

	}

}
