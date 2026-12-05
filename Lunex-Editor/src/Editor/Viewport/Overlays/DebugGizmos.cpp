#include "stpch.h"
#include "DebugGizmos.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Renderer/Renderer2D.h"
#include "Physics/Debug/ColliderWireframe.h"

#include <glm/gtc/matrix_transform.hpp>

namespace Lunex::DebugGizmos {

	namespace {
		glm::mat4 TRS(const glm::vec3& translation, const glm::vec3& rotation, const glm::vec3& scale) {
			return glm::translate(glm::mat4(1.0f), translation) * glm::toMat4(glm::quat(rotation)) * glm::scale(glm::mat4(1.0f), scale);
		}
	}

	void DrawColliders2D(Scene& scene, const glm::vec4& color) {
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, BoxCollider2DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& box = e.GetComponent<BoxCollider2DComponent>();
			const glm::mat4 transform = glm::translate(glm::mat4(1.0f), tc.Translation + glm::vec3(box.Offset, 0.001f))
				* glm::rotate(glm::mat4(1.0f), tc.Rotation.z, glm::vec3(0.0f, 0.0f, 1.0f))
				* glm::scale(glm::mat4(1.0f), tc.Scale * glm::vec3(box.Size * 2.0f, 1.0f));
			Renderer2D::DrawRect(transform, color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CircleCollider2DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& circle = e.GetComponent<CircleCollider2DComponent>();
			const glm::mat4 transform = glm::translate(glm::mat4(1.0f), tc.Translation + glm::vec3(circle.Offset, 0.001f))
				* glm::scale(glm::mat4(1.0f), tc.Scale * glm::vec3(circle.Radius * 2.0f));
			Renderer2D::DrawCircle(transform, color, 0.01f);
		}
	}

	void DrawColliders3D(Scene& scene, const glm::vec4& color) {
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, BoxCollider3DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& box = e.GetComponent<BoxCollider3DComponent>();
			Renderer2D::DrawWireBox(TRS(tc.Translation + box.Offset, tc.Rotation, tc.Scale * (box.HalfExtents * 2.0f)), color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, SphereCollider3DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& sphere = e.GetComponent<SphereCollider3DComponent>();
			const glm::mat4 transform = glm::translate(glm::mat4(1.0f), tc.Translation + sphere.Offset)
				* glm::scale(glm::mat4(1.0f), tc.Scale * glm::vec3(sphere.Radius * 2.0f));
			Renderer2D::DrawWireSphere(transform, color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CapsuleCollider3DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& capsule = e.GetComponent<CapsuleCollider3DComponent>();
			Renderer2D::DrawWireCapsule(TRS(tc.Translation + capsule.Offset, tc.Rotation, tc.Scale), capsule.Radius, capsule.Height, color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CylinderCollider3DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& cylinder = e.GetComponent<CylinderCollider3DComponent>();
			Renderer2D::DrawWireCylinder(TRS(tc.Translation + cylinder.Offset, tc.Rotation, tc.Scale * (cylinder.HalfExtents * 2.0f)), color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, ConeCollider3DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& cone = e.GetComponent<ConeCollider3DComponent>();
			const float radius = cone.Radius * std::max(tc.Scale.x, tc.Scale.z);
			Renderer2D::DrawWireCone(TRS(tc.Translation + cone.Offset, tc.Rotation, glm::vec3(1.0f)), radius, cone.Height * tc.Scale.y, color);
		}
		// Mesh colliders: hull (convex) or triangle edges (concave) of the actual collision shape
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, MeshCollider3DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& mesh = e.GetComponent<MeshCollider3DComponent>();
			const bool convex = mesh.Type == MeshCollider3DComponent::CollisionType::Convex;

			const std::vector<glm::vec3>* edges = nullptr;
			if (mesh.UseEntityMesh && e.HasComponent<MeshComponent>())
				edges = &ColliderWireframe::GetModelEdges(e.GetComponent<MeshComponent>().MeshModel, convex);
			else if (!mesh.Vertices.empty())
				edges = &ColliderWireframe::GetCustomEdges(mesh.Vertices, mesh.Indices, convex);
			if (!edges || edges->empty()) continue;

			// Same transform the physics body uses
			const glm::mat4 transform = TRS(tc.Translation, tc.Rotation, tc.Scale);
			for (size_t i = 0; i + 1 < edges->size(); i += 2) {
				const glm::vec3 a = glm::vec3(transform * glm::vec4((*edges)[i], 1.0f));
				glm::vec3 b = glm::vec3(transform * glm::vec4((*edges)[i + 1], 1.0f));
				Renderer2D::DrawLine(a, b, color);
			}
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CharacterController3DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& controller = e.GetComponent<CharacterController3DComponent>();
			Renderer2D::DrawWireCapsule(TRS(tc.Translation, tc.Rotation, tc.Scale), controller.Radius, controller.Height, color);
		}
	}

	void DrawSkeletons(Scene& scene) {
		const float previousWidth = Renderer2D::GetLineWidth();
		Renderer2D::SetLineWidth(2.0f);
		for (auto id : scene.GetAllEntitiesWith<MeshComponent, AnimatorComponent>()) {
			Entity e{ id, &scene };
			const auto& mesh = e.GetComponent<MeshComponent>();
			const auto& animator = e.GetComponent<AnimatorComponent>();
			if (!animator.ShowSkeleton || !mesh.MeshModel || !mesh.MeshModel->IsSkinned()) continue;

			const auto& nodes = mesh.MeshModel->GetSkeleton()->Nodes;
			const auto& pose = animator.NodeTransforms;
			if (pose.size() != nodes.size()) continue;   // filled by AnimationSystem next frame

			const glm::mat4 world = scene.GetWorldTransform(e);
			for (size_t i = 0; i < nodes.size(); i++) {
				const int parent = nodes[i].Parent;
				// Only segments between two bones
				if (parent < 0 || nodes[i].BoneIndex < 0 || nodes[parent].BoneIndex < 0) continue;
				const bool selected = animator.EditorSelectedNode >= 0 &&
					(static_cast<int>(i) == animator.EditorSelectedNode || parent == animator.EditorSelectedNode);
				const bool debugged = nodes[i].BoneIndex == animator.DebugWeightsBone;
				const glm::vec4 color = selected ? glm::vec4(0.2f, 0.85f, 1.0f, 1.0f)
					: debugged ? glm::vec4(1.0f, 0.35f, 0.1f, 1.0f) : glm::vec4(1.0f, 0.85f, 0.2f, 1.0f);
				const glm::vec3 from = glm::vec3(world * pose[parent][3]);
				glm::vec3 to = glm::vec3(world * pose[i][3]);
				Renderer2D::DrawLine(from, to, color);
			}
		}
		Renderer2D::SetLineWidth(previousWidth);
	}

}
