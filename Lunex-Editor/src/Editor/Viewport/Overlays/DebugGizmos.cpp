#include "stpch.h"
#include "DebugGizmos.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Systems/DestructionSystem.h"
#include "Renderer/Renderer2D.h"
#include "Physics/Debug/ColliderWireframe.h"
#include "Scene/Systems/NavigationSystem.h"
#include "Scene/Systems/SoftBodySystem.h"
#include "Scene/Systems/WaterSystem.h"

#include <glm/gtc/matrix_transform.hpp>

namespace Lunex::DebugGizmos {

	namespace {
		glm::mat4 TRS(const glm::vec3& translation, const glm::vec3& rotation, const glm::vec3& scale) {
			return glm::translate(glm::mat4(1.0f), translation) * glm::toMat4(glm::quat(rotation)) * glm::scale(glm::mat4(1.0f), scale);
		}
		// Where the body is created (PhysicsSystem3D::CreateBodyFor)
		glm::vec3 Center(const TransformComponent& tc, const glm::vec3& offset) { return tc.Translation + glm::quat(tc.Rotation) * (tc.Scale * offset); }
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
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& box = e.GetComponent<BoxCollider3DComponent>();
			Renderer2D::DrawWireBox(TRS(Center(tc, box.Offset), tc.Rotation, tc.Scale * (box.HalfExtents * 2.0f)), color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, SphereCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& sphere = e.GetComponent<SphereCollider3DComponent>();
			const glm::mat4 transform = glm::translate(glm::mat4(1.0f), Center(tc, sphere.Offset))
				* glm::scale(glm::mat4(1.0f), tc.Scale * glm::vec3(sphere.Radius * 2.0f));
			Renderer2D::DrawWireSphere(transform, color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CapsuleCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& capsule = e.GetComponent<CapsuleCollider3DComponent>();
			Renderer2D::DrawWireCapsule(TRS(Center(tc, capsule.Offset), tc.Rotation, tc.Scale), capsule.Radius, capsule.Height, color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CylinderCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& cylinder = e.GetComponent<CylinderCollider3DComponent>();
			Renderer2D::DrawWireCylinder(TRS(Center(tc, cylinder.Offset), tc.Rotation, tc.Scale * (cylinder.HalfExtents * 2.0f)), color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, ConeCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& cone = e.GetComponent<ConeCollider3DComponent>();
			const float radius = cone.Radius * std::max(tc.Scale.x, tc.Scale.z);
			Renderer2D::DrawWireCone(TRS(Center(tc, cone.Offset), tc.Rotation, glm::vec3(1.0f)), radius, cone.Height * tc.Scale.y, color);
		}
		// Mesh colliders: hull (convex) or triangle edges (concave) of the actual collision shape
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, MeshCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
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
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& controller = e.GetComponent<CharacterController3DComponent>();
			Renderer2D::DrawWireCapsule(TRS(tc.Translation, tc.Rotation, tc.Scale), controller.Radius, controller.Height, color);
		}
	}

	void DrawGas(Scene& scene, Entity active) {
		const auto related = [&](Entity e) {   // it, its parent or one of its children
			return active && (e == active || scene.GetParent(e) == active || scene.GetParent(active) == e);
		};
		for (auto id : scene.GetAllEntitiesWith<GasDomainComponent>()) {
			Entity e{ id, &scene };
			if (!scene.IsHidden(id)) Renderer2D::DrawWireBox(scene.GetWorldTransform(e), { 1.0f, 0.62f, 0.25f, related(e) ? 0.9f : 0.18f });
		}
		for (auto id : scene.GetAllEntitiesWith<GasSourceComponent>()) {
			Entity e{ id, &scene };
			if (scene.IsHidden(id) || !related(e)) continue;
			const auto& s = e.GetComponent<GasSourceComponent>();
			if (s.Shape == GasSourceComponent::SourceShape::Particles) continue;   // (the emitter's own gizmo shows where)
			const glm::mat4 world = scene.GetWorldTransform(e);
			const glm::vec4 color = s.IsFeeding() ? glm::vec4(1.0f, 0.35f, 0.1f, 1.0f) : glm::vec4(0.75f, 0.5f, 0.4f, 0.7f);
			if (s.Shape == GasSourceComponent::SourceShape::Sphere) Renderer2D::DrawWireSphere(world, color);
			else if (s.Shape == GasSourceComponent::SourceShape::Box) Renderer2D::DrawWireBox(world, color);
			else Renderer2D::DrawWireCylinder(world, color);
			// Where it blows
			if (glm::length(s.Velocity) > 0.05f) {
				const glm::vec3 from(world[3]);
				glm::vec3 to = from + glm::mat3(glm::normalize(world[0]), glm::normalize(world[1]), glm::normalize(world[2])) * s.Velocity * 0.25f;
				Renderer2D::DrawLine(from, to, color);
			}
		}
	}

	void DrawCracks(Scene& scene, Entity active) {
		if (!active || !active.HasComponent<DestructibleComponent>() || scene.IsHidden(active)) return;
		auto& destructible = active.GetComponent<DestructibleComponent>();
		destructible.Inspected = true;
		const std::vector<glm::vec3>* cracks = DestructionSystem::CracksOf(destructible);
		if (!cracks || destructible.Explode > 0.0f || cracks->size() > 60000) return;
		const TransformComponent pose = scene.GetWorldPose(active);
		const glm::mat4 world = TRS(pose.Translation, pose.Rotation, glm::vec3(1.0f));
		for (size_t i = 0; i + 1 < cracks->size(); i += 2) {
			glm::vec3 to = glm::vec3(world * glm::vec4((*cracks)[i + 1], 1.0f));
			Renderer2D::DrawLine(glm::vec3(world * glm::vec4((*cracks)[i], 1.0f)), to, { 1.0f, 0.75f, 0.35f, 0.85f });
		}
	}

	void DrawWater(Scene& scene, Entity active) {
		if (!active || !active.HasComponent<WaterComponent>() || scene.IsHidden(active)) return;
		std::vector<glm::vec3> outline, current;
		WaterSystem::LinesOf(active.GetComponent<WaterComponent>(), outline, current);
		for (size_t i = 0; i + 1 < outline.size(); i += 2) {
			glm::vec3 to = outline[i + 1];
			Renderer2D::DrawLine(outline[i], to, { 0.3f, 0.75f, 1.0f, 0.9f });
		}
		for (size_t i = 0; i + 1 < current.size(); i += 2) {
			glm::vec3 to = current[i + 1];
			Renderer2D::DrawLine(current[i], to, { 0.75f, 0.95f, 1.0f, 0.55f });
		}
	}

	void DrawSoftBody(Scene& scene, Entity active) {
		if (!active || !active.HasComponent<SoftBodyComponent>() || scene.IsHidden(active)) return;
		auto& soft = active.GetComponent<SoftBodyComponent>();
		soft.Inspected = true;
		std::vector<glm::vec3> lines, attached;
		SoftBodySystem::CellsOf(scene, active, lines, attached);
		if (lines.size() < 60000)
			for (size_t i = 0; i + 1 < lines.size(); i += 2) {
				glm::vec3 to = lines[i + 1];
				Renderer2D::DrawLine(lines[i], to, { 0.45f, 0.85f, 1.0f, 0.55f });
			}
		const glm::vec4 held(1.0f, 0.62f, 0.2f, 1.0f);
		for (const glm::vec3& p : attached) Renderer2D::DrawWireBox(glm::scale(glm::translate(glm::mat4(1.0f), p), glm::vec3(0.03f)), held);
		if (soft.Attached == SoftBodyComponent::Hold::Around && scene.GetMode() == SceneMode::Edit)
			Renderer2D::DrawWireSphere(glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(scene.GetWorldTransform(active) * glm::vec4(soft.AttachPoint, 1.0f))), glm::vec3(soft.AttachRadius)), held);
	}

	void DrawNavigation(Scene& scene) {
		auto box = [](const glm::mat4& world, const glm::vec3& size, const glm::vec4& color) { Renderer2D::DrawWireBox(world * glm::scale(glm::mat4(1.0f), size), color); };
		for (auto id : scene.GetAllEntitiesWith<NavMeshVolumeComponent>()) {
			Entity e{ id, &scene };
			box(scene.GetWorldTransform(e), e.GetComponent<NavMeshVolumeComponent>().Size, { 0.35f, 0.65f, 1.0f, 0.8f });
		}
		for (auto id : scene.GetAllEntitiesWith<NavModifierComponent>()) {
			Entity e{ id, &scene };
			const auto& m = e.GetComponent<NavModifierComponent>();
			box(scene.GetWorldTransform(e), m.Size, m.Walkable ? glm::vec4(1.0f, 0.6f, 0.15f, 1.0f) : glm::vec4(1.0f, 0.25f, 0.2f, 1.0f));
		}
		for (auto id : scene.GetAllEntitiesWith<NavObstacleComponent>()) {
			Entity e{ id, &scene };
			const auto& o = e.GetComponent<NavObstacleComponent>();
			box(scene.GetWorldTransform(e), o.Size, o.Enabled ? glm::vec4(1.0f, 0.3f, 0.3f, 1.0f) : glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		}
		for (auto id : scene.GetAllEntitiesWith<NavLinkComponent>()) {
			Entity e{ id, &scene };
			const auto& l = e.GetComponent<NavLinkComponent>();
			const glm::mat4 world = scene.GetWorldTransform(e);
			const glm::vec3 a = glm::vec3(world * glm::vec4(l.Start, 1.0f)), b = glm::vec3(world * glm::vec4(l.End, 1.0f));
			const glm::vec4 color(0.75f, 0.45f, 1.0f, 1.0f);
			const float lift = std::max(l.JumpHeight, 0.25f + glm::length(b - a) * 0.15f);
			glm::vec3 last = a;
			for (int i = 1; i <= 12; i++) {
				const float t = i / 12.0f;
				glm::vec3 p = glm::mix(a, b, t) + glm::vec3(0.0f, 4.0f * lift * t * (1.0f - t), 0.0f);
				Renderer2D::DrawLine(last, p, color);
				last = p;
			}
			for (const glm::vec3& end : { a, b })
				Renderer2D::DrawWireCylinder(glm::translate(glm::mat4(1.0f), end) * glm::scale(glm::mat4(1.0f), glm::vec3(l.Radius * 2.0f, 0.05f, l.Radius * 2.0f)), color);
		}

		NavigationSystem* nav = NavigationSystem::Of(scene);
		Navigation::NavMesh* mesh = nav ? nav->GetNavMesh() : nullptr;
		if (!mesh) return;
		// The geometry changes only when a tile changes
		struct Cache { const void* Mesh = nullptr; uint64_t Revision = 0; std::vector<Navigation::NavMesh::DebugTriangle> Triangles; std::vector<glm::vec3> Edges, Links; };
		static Cache s_Cache;
		if (s_Cache.Mesh != mesh || s_Cache.Revision != mesh->GetRevision()) {
			s_Cache.Mesh = mesh;
			s_Cache.Revision = mesh->GetRevision();
			mesh->GetDebugGeometry(s_Cache.Triangles, s_Cache.Edges, s_Cache.Links);
		}
		const glm::vec3 up(0.0f, 0.04f, 0.0f);
		for (const auto& t : s_Cache.Triangles) {
			const glm::vec4 color = t.Area == Navigation::Areas::kWalkable ? glm::vec4(0.2f, 0.85f, 0.45f, 0.35f) : glm::vec4(1.0f, 0.6f, 0.15f, 0.4f);
			Renderer2D::DrawTriangle(t.A + up, t.B + up, t.C + up, color);
		}
		for (size_t i = 0; i + 1 < s_Cache.Edges.size(); i += 2) {
			glm::vec3 b = s_Cache.Edges[i + 1] + up;
			Renderer2D::DrawLine(s_Cache.Edges[i] + up, b, { 0.1f, 0.45f, 0.2f, 1.0f });
		}

		// The agents and their ways
		std::vector<NavigationSystem::DebugAgent> agents;
		nav->GetDebugAgents(agents);
		for (const auto& a : agents) {
			Renderer2D::DrawWireCylinder(glm::translate(glm::mat4(1.0f), a.Position + up) * glm::scale(glm::mat4(1.0f), glm::vec3(a.Radius * 2.0f, 0.05f, a.Radius * 2.0f)), { 0.3f, 0.75f, 1.0f, 1.0f });
			glm::vec3 last = a.Position + up;
			for (const glm::vec3& corner : a.Corners) {
				glm::vec3 p = corner + up;
				Renderer2D::DrawLine(last, p, { 1.0f, 0.9f, 0.25f, 1.0f });
				last = p;
			}
		}
	}

	void DrawSkeletons(Scene& scene) {
		const float previousWidth = Renderer2D::GetLineWidth();
		Renderer2D::SetLineWidth(2.0f);
		for (auto id : scene.GetAllEntitiesWith<MeshComponent, AnimatorComponent>()) {
			Entity e{ id, &scene };
			const auto& mesh = e.GetComponent<MeshComponent>();
			const auto& animator = e.GetComponent<AnimatorComponent>();
			if (!animator.ShowSkeleton || !mesh.MeshModel || !mesh.MeshModel->IsSkinned() || scene.IsHidden(id)) continue;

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
