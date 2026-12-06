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
	}

	void LookThroughCamera(EditorCamera& camera, Scene& scene, Entity selected) {
		// Like Blender: the selected camera, else the scene's primary one
		Entity through = (selected && selected.HasComponent<CameraComponent>()) ? selected : scene.GetPrimaryCameraEntity();
		if (!through || !through.HasComponent<CameraComponent>()) return;
		const glm::mat4 world = scene.GetWorldTransform(through);
		camera.SetFromTransform(glm::vec3(world[3]), -glm::normalize(glm::vec3(world[2])));
	}

	void OrbitStep(EditorCamera& camera, int right, int down) {
		camera.Orbit(kOrbitStep * static_cast<float>(right), kOrbitStep * static_cast<float>(down));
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

}
