#pragma once

/**
 * @file ViewportNavigation.h
 * @brief Moving the editor camera to what the user wants to see: framing an entity (F, numpad
 * period) and the Blender numpad views (1 / 3 / 7 front / right / top, Ctrl the opposite side,
 * 9 opposite, 5 perspective / orthographic, 2 / 4 / 6 / 8 orbit, 0 through a camera).
 */

#include "Core/KeyCodes.h"
#include "Scene/Entity.h"

namespace Lunex {

	class Scene;
	class EditorCamera;

	namespace ViewportNavigation {

		// Fits the entity's mesh bounds in view (a unit sphere at its position without a mesh)
		void Frame(EditorCamera& camera, Scene& scene, Entity entity);

		// Numpad view keys; false when the key is not one of them. 0 looks through the selected
		// camera, else through the scene's primary camera
		bool ApplyNumpadView(EditorCamera& camera, Scene& scene, Entity selected, KeyCode key, bool ctrl);

	}

}
