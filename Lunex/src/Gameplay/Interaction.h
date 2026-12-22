#pragma once

/**
 * @file Interaction.h
 * @brief Finds what an Interactor has in front of it and uses it. The interface reads the variables
 * interact.available (0 / 1), interact.prompt, interact.key, interact.name and interact.progress (0..1).
 */

#include "Scene/Entity.h"

namespace Lunex {

	class Scene;

	namespace Interaction {

		// Every interactor of the scene: focus, key, hold, events
		void Update(Scene& scene, float dt);
		// `who` uses `target` now, whatever the distance. False when it is off, used up, waiting or asks for a tag it does not have
		bool Use(Scene& scene, Entity who, Entity target);
		bool CanUse(Entity who, Entity target);
		// The game stopped: no prompt is left
		void Reset();

	}

}
