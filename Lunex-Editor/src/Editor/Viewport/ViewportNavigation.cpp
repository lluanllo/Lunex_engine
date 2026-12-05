#include "stpch.h"
#include "ViewportNavigation.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Camera/EditorCamera.h"
#include "Resources/Mesh/Mesh.h"

#include <limits>

namespace Lunex::ViewportNavigation {

	namespace {
		const float kOrbitStep = glm::radians(15.0f);

		void LookThroughCamera(EditorCamera& camera, Scene& scene, Entity selected) {
			// Like Blender: the selected camera, else the scene's primary one
			Entity through = (selected && selected.HasComponent<CameraComponent>()) ? selected : scene.GetPrimaryCameraEntity();
			if (!through || !through.HasComponent<CameraComponent>()) return;
			const glm::mat4 world = scene.GetWorldTransform(through);
			camera.SetFromTransform(glm::vec3(world[3]), -glm::normalize(glm::vec3(world[2])));
		}
	}

	void Frame(EditorCamera& camera, Scene& scene, Entity entity) {
		if (!entity) return;
		const glm::mat4 world = scene.GetWorldTransform(entity);
		glm::vec3 center = glm::vec3(world[3]);
		float radius = 1.0f;

		if (entity.HasComponent<MeshComponent>() && entity.GetComponent<MeshComponent>().MeshModel) {
			glm::vec3 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
			for (const auto& mesh : entity.GetComponent<MeshComponent>().MeshModel->GetMeshes()) {
				glm::vec3 a, b;
				Mesh::TransformAABB(world, mesh->GetAABBMin(), mesh->GetAABBMax(), a, b);
				lo = glm::min(lo, a);
				hi = glm::max(hi, b);
			}
			if (lo.x <= hi.x) {
				center = (lo + hi) * 0.5f;
				radius = glm::length(hi - lo) * 0.5f;
			}
		}
		camera.Focus(center, radius);
	}

	bool ApplyNumpadView(EditorCamera& camera, Scene& scene, Entity selected, KeyCode key, bool ctrl) {
		using Axis = EditorCamera::ViewAxis;
		switch (key) {
			case Key::KP1: camera.SnapToAxis(ctrl ? Axis::Back : Axis::Front); return true;
			case Key::KP3: camera.SnapToAxis(ctrl ? Axis::Left : Axis::Right); return true;
			case Key::KP7: camera.SnapToAxis(ctrl ? Axis::Bottom : Axis::Top); return true;
			case Key::KP9: camera.ViewOpposite(); return true;
			case Key::KP5: camera.ToggleOrthographic(); return true;
			case Key::KP4: camera.Orbit(-kOrbitStep, 0.0f); return true;
			case Key::KP6: camera.Orbit(kOrbitStep, 0.0f); return true;
			case Key::KP8: camera.Orbit(0.0f, -kOrbitStep); return true;
			case Key::KP2: camera.Orbit(0.0f, kOrbitStep); return true;
			case Key::KPDecimal: Frame(camera, scene, selected); return true;
			case Key::KP0: LookThroughCamera(camera, scene, selected); return true;
			default: return false;
		}
	}

}
