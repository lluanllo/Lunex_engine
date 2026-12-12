#include "stpch.h"
#include "CameraViewLock.h"
#include "ViewportNavigation.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Camera/EditorCamera.h"

#include <glm/gtc/constants.hpp>

namespace Lunex {

	bool CameraViewLock::Update(bool wanted, EditorCamera& view, Scene& scene, Entity selected) {
		if (!wanted) {
			if (IsLocked()) Unlock(view);
			return true;
		}
		if (!IsLocked()) return Lock(view, scene, selected);

		Entity camera = scene.GetEntityByUUID(*m_Camera);
		if (!camera || !scene.IsEntityValid(camera) || !camera.HasComponent<CameraComponent>()) {
			Unlock(view);
			return false;
		}
		ViewportNavigation::PlaceCamera(view, scene, camera);
		return true;
	}

	bool CameraViewLock::Lock(EditorCamera& view, Scene& scene, Entity selected) {
		Entity camera = ViewportNavigation::ViewedCamera(scene, selected);
		if (!camera) return false;
		m_Camera = camera.GetUUID();
		m_ViewFieldOfView = view.GetFieldOfView();
		ViewportNavigation::LookThroughCamera(view, scene, camera);
		const SceneCamera& lens = camera.GetComponent<CameraComponent>().Camera;
		if (lens.GetProjectionType() == SceneCamera::ProjectionType::Perspective)
			view.SetFieldOfView(glm::degrees(lens.GetPerspectiveVerticalFOV()));
		return true;
	}

	void CameraViewLock::Unlock(EditorCamera& view) {
		m_Camera.reset();
		view.SetFieldOfView(m_ViewFieldOfView);
	}

}
