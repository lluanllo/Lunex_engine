#pragma once

/**
 * @file CameraViewLock.h
 * @brief Blender's Lock Camera to View: the editor view jumps into a scene camera, takes its field
 * of view, and from then on every move of the view moves that camera. Unlocking gives the view
 * back its own field of view. Locked while ViewportSettings::LockCameraToView is on.
 */

#include "Core/UUID.h"

#include <optional>

namespace Lunex {

	class Scene;
	class Entity;
	class EditorCamera;

	class CameraViewLock {
	public:
		// Follows `wanted` (the setting of the viewport) once a frame, after the editor camera moved.
		// Returns false when the lock cannot hold (no camera, the camera is gone): the setting goes off
		bool Update(bool wanted, EditorCamera& view, Scene& scene, Entity selected);
		bool IsLocked() const { return m_Camera.has_value(); }

	private:
		bool Lock(EditorCamera& view, Scene& scene, Entity selected);
		void Unlock(EditorCamera& view);

		std::optional<UUID> m_Camera;
		float m_ViewFieldOfView = 45.0f;   // degrees, given back on unlock
	};

}
