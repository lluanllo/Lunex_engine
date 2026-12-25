#include "stpch.h"
#include "ViewportNavigation.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Camera/EditorCamera.h"
#include "Resources/Mesh/Mesh.h"

#include <algorithm>
#include <limits>

namespace Lunex::ViewportNavigation {

	namespace {
		const float kOrbitStep = glm::radians(15.0f);
	}

	Entity ViewedCamera(Scene& scene, Entity selected) {
		// Like Blender: the selected camera, else the scene's primary one
		Entity through = (selected && selected.HasComponent<CameraComponent>()) ? selected : scene.GetPrimaryCameraEntity();
		return through && through.HasComponent<CameraComponent>() ? through : Entity();
	}

	void LookThroughCamera(EditorCamera& camera, Scene& scene, Entity selected) {
		Entity through = ViewedCamera(scene, selected);
		if (!through) return;
		const glm::mat4 world = scene.GetWorldTransform(through);
		camera.SetFromTransform(glm::vec3(world[3]), -glm::normalize(glm::vec3(world[2])));
	}

	void PlaceCamera(const EditorCamera& camera, Scene& scene, Entity cameraEntity) {
		const glm::mat4 old = scene.GetWorldTransform(cameraEntity);
		const glm::vec3 scale(glm::length(glm::vec3(old[0])), glm::length(glm::vec3(old[1])), glm::length(glm::vec3(old[2])));
		// The editor camera's view matrix is the inverse of its world transform (no roll, no scale)
		glm::mat4 world = glm::inverse(camera.GetViewMatrix());
		world[0] *= scale.x;
		world[1] *= scale.y;
		world[2] *= scale.z;
		scene.SetWorldTransform(cameraEntity, world);
	}

	bool CameraToView(const EditorCamera& camera, Scene& scene, Entity selected) {
		Entity target = ViewedCamera(scene, selected);
		if (!target) return false;
		PlaceCamera(camera, scene, target);
		return true;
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
		// What has no mesh but takes up a place
		else if (entity.HasComponent<AudioReverbZoneComponent>()) {
			const auto& z = entity.GetComponent<AudioReverbZoneComponent>();
			radius = z.Form == static_cast<int>(AudioReverbZoneComponent::Shape::Box) ? glm::length(z.Size) * 0.5f : z.Radius;
			radius += z.Falloff;
		}
		else if (entity.HasComponent<CurveComponent>() && !entity.GetComponent<CurveComponent>().Points.empty()) {
			glm::vec3 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
			for (const auto& point : entity.GetComponent<CurveComponent>().Points) {
				const glm::vec3 p = glm::vec3(world * glm::vec4(point.Position, 1.0f));
				lo = glm::min(lo, p);
				hi = glm::max(hi, p);
			}
			center = (lo + hi) * 0.5f;
			radius = std::max(glm::length(hi - lo) * 0.5f, 1.0f);
		}
		camera.Focus(center, radius);
	}

}
