#pragma once

/**
 * @file ViewportNavigation.h
 * @brief Moving the editor camera to what the user wants to see: framing an entity, looking
 * through a camera, orbiting in steps. The keys (Blender numpad views) are the View.* actions
 * of Editor/Commands/EditorActions.
 */

#include "Scene/Entity.h"

namespace Lunex {

	class Scene;
	class EditorCamera;

	namespace ViewportNavigation {

		// Fits the entity's mesh bounds in view (a unit sphere at its position without a mesh)
		void Frame(EditorCamera& camera, Scene& scene, Entity entity);

		// Looks through the selected camera, else through the scene's primary camera
		void LookThroughCamera(EditorCamera& camera, Scene& scene, Entity selected);
		// Orbits in steps of 15 degrees (numpad 4 / 6 / 8 / 2)
		void OrbitStep(EditorCamera& camera, int right, int down);

	}

}
