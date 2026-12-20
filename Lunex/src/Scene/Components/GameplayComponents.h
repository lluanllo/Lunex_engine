#pragma once

/**
 * @file GameplayComponents.h
 * @brief Gameplay tags and interaction: what the player can use, and who uses it.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {

	// Labels with levels: "Enemy.Flying" is also an "Enemy" (Gameplay/GameplayTags.h)
	struct GameplayTagsComponent {
		std::vector<std::string> Tags;
	};

	// Something that can be used: a door, a chest, a lever, a person to talk to.
	// The script of the entity gets OnInteract, its blueprint On Interact
	struct InteractableComponent {
		bool Enabled = true;
		std::string Prompt = "Use";            // for the interface: {interact.prompt}
		float Distance = 0.0f;                 // 0: the reach of who looks
		float HoldTime = 0.0f;                 // seconds that the key has to be held
		int Priority = 0;                      // the highest wins when several are in reach
		std::string RequiredTag;               // gameplay tag that who uses it must have
		bool Once = false;
		float Cooldown = 0.0f;                 // seconds until it can be used again
		glm::vec3 Offset{ 0.0f };              // the point to look at, from the entity
		// Without scripts: an event (OnEvent, Custom Event) sent when it is used
		std::string Event;
		uint64_t EventTarget = 0;              // entity UUID; 0: this one

		// Runtime (GameplaySystem)
		bool Used = false;
		float Waiting = 0.0f;                  // cooldown left

		InteractableComponent() = default;
		InteractableComponent(const InteractableComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		InteractableComponent(InteractableComponent&&) = default;
		InteractableComponent& operator=(InteractableComponent&&) = default;
		InteractableComponent& operator=(const InteractableComponent& o) {
			Enabled = o.Enabled; Prompt = o.Prompt; Distance = o.Distance; HoldTime = o.HoldTime; Priority = o.Priority; RequiredTag = o.RequiredTag;
			Once = o.Once; Cooldown = o.Cooldown; Offset = o.Offset; Event = o.Event; EventTarget = o.EventTarget;
			Used = false; Waiting = 0.0f;
			return *this;
		}
	};
#define LNX_INTERACTABLE_FIELDS(F) F(Enabled) F(Prompt) F(Distance) F(HoldTime) F(Priority) F(RequiredTag) F(Once) F(Cooldown) F(Offset) F(Event) F(EventTarget)

	// The player: finds the best Interactable in front of it and uses it with a key
	struct InteractorComponent {
		bool Enabled = true;
		float Reach = 2.5f;
		float ViewAngle = 70.0f;               // degrees, the whole cone
		bool UseCamera = true;                 // looks where the main camera looks; off: where the entity looks (-Z)
		bool NeedsSight = true;                // nothing solid in between
		glm::vec3 Eyes{ 0.0f, 0.6f, 0.0f };    // from the entity
		std::string Key = "E";
		std::string Button = "X";              // of the gamepad; empty: none

		// Runtime (GameplaySystem)
		uint64_t Focused = 0;                  // what it would use now
		float Progress = 0.0f;                 // 0..1 of the hold
		bool Down = false, Spent = false;      // the key; already used with this press
	};
#define LNX_INTERACTOR_FIELDS(F) F(Enabled) F(Reach) F(ViewAngle) F(UseCamera) F(NeedsSight) F(Eyes) F(Key) F(Button)

}
