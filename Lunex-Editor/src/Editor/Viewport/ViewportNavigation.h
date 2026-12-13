#pragma once

/**
 * @file ViewportNavigation.h
 * @brief Moving the editor camera to what the user wants to see: framing an entity, looking
 * through a camera (or moving a camera to the view), orbiting in steps. The keys (Blender numpad views) are the View.* actions
 * of Editor/Commands/EditorActions.
 */

#include "Scene/Entity.h"

namespace Lunex {

	class Scene;
	class EditorCamera;

	namespace ViewportNavigation {

		// Fits the entity's mesh bounds in view (a unit sphere at its position without a mesh)
		void Frame(EditorCamera& camera, Scene& scene, Entity entity);

		// The selected camera, else the scene's primary camera (empty without one)
		Entity ViewedCamera(Scene& scene, Entity selected);
		// Looks through the selected camera, else through the scene's primary camera
		void LookThroughCamera(EditorCamera& camera, Scene& scene, Entity selected);
		// Blender's Camera to View: that camera takes the editor camera's place (its scale is kept)
		bool CameraToView(const EditorCamera& camera, Scene& scene, Entity selected);
		// Puts the camera entity where the editor camera is
		void PlaceCamera(const EditorCamera& camera, Scene& scene, Entity cameraEntity);
		// Orbits in steps of 15 degrees (numpad 4 / 6 / 8 / 2)
		void OrbitStep(EditorCamera& camera, int right, int down);

	}

}
