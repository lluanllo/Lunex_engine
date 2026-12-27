#include "stpch.h"
#include "PhysicsGrab.h"

#include "Physics/BodyOwner.h"
#include "Physics/Physics.h"
#include "Physics/SoftBody/SoftBodySolver.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/CableSystem.h"
#include "Scene/Systems/ClothSystem.h"
#include "Scene/Systems/DestructionSystem.h"
#include "Scene/Systems/SoftBodySystem.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kSoftFollow = 14.0f;       // 1/s
		constexpr float kSoftSpeed = 20.0f;        // m/s
		constexpr float kSoftPull = 400.0f;        // m/s2 on the points that are held
		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }

		btDiscreteDynamicsWorld* WorldOf(Scene& scene) {
			auto* system = scene.GetSystem<PhysicsSystem3D>();
			PhysicsWorld* world = system && system->IsInitialized() ? PhysicsCore::Get().GetWorld() : nullptr;
			return world ? world->GetDynamicsWorld() : nullptr;
		}

		// The first thing that is there to touch: not the triggers
		struct Nearest : btCollisionWorld::ClosestRayResultCallback {
			using ClosestRayResultCallback::ClosestRayResultCallback;
			bool needsCollision(btBroadphaseProxy* proxy) const override { return static_cast<const btCollisionObject*>(proxy->m_clientObject)->hasContactResponse(); }
		};

		glm::vec3 Shorten(const glm::vec3& v, float most) {
			const float length = glm::length(v);
			return length > most ? v * (most / length) : v;
		}
	}

	PhysicsGrab::Hit PhysicsGrab::Look(Scene& scene, const glm::vec3& from, const glm::vec3& direction, float distance) {
		Hit hit;
		btDiscreteDynamicsWorld* world = WorldOf(scene);
		if (!world) return hit;
		const glm::vec3 to = from + direction * distance;
		Nearest ray(Bt(from), Bt(to));
		world->rayTest(ray.m_rayFromWorld, ray.m_rayToWorld, ray);
		if (ray.hasHit()) {
			const entt::entity owner = BodyOwner::Of(ray.m_collisionObject);
			Entity entity{ owner, &scene };
			hit.Of = owner != entt::null && scene.IsEntityValid(entity) ? entity : Entity{};
			hit.Is = BodyOwner::IsSoft(ray.m_collisionObject) ? Hit::Kind::Soft : Hit::Kind::Body;
			hit.Point = Glm(ray.m_hitPointWorld);
			hit.Normal = Glm(ray.m_hitNormalWorld);
			hit.Distance = ray.m_closestHitFraction * distance;
			hit.Body = const_cast<btRigidBody*>(btRigidBody::upcast(ray.m_collisionObject));
			hit.Moves = hit.Is == Hit::Kind::Soft || (hit.Body && !hit.Body->isStaticOrKinematicObject());
		}
		for (auto e : scene.GetAllEntitiesWith<ClothComponent>()) {
			Entity entity{ e, &scene };
			float at = hit.Is == Hit::Kind::Nothing ? distance : hit.Distance;
			glm::vec3 normal;
			if (scene.IsHidden(e) || !ClothSystem::Meets(entity.GetComponent<ClothComponent>(), from, direction, at, normal)) continue;
			hit = {};
			hit.Is = Hit::Kind::Cloth;
			hit.Of = entity;
			hit.Point = from + direction * at;
			hit.Normal = normal;
			hit.Distance = at;
			hit.Moves = true;
		}
		for (auto e : scene.GetAllEntitiesWith<CableComponent>()) {
			Entity entity{ e, &scene };
			float at = hit.Is == Hit::Kind::Nothing ? distance : hit.Distance, along = 0.0f;
			if (scene.IsHidden(e) || !CableSystem::Meets(entity.GetComponent<CableComponent>(), from, direction, at, along)) continue;
			hit = {};
			hit.Is = Hit::Kind::Cable;
			hit.Of = entity;
			hit.Point = from + direction * at;
			hit.Normal = -direction;
			hit.Distance = at;
			hit.Along = along;
			hit.Moves = true;
		}
		return hit;
	}

	bool PhysicsGrab::Take(Scene& scene, const Hit& hit) {
		Drop();
		btDiscreteDynamicsWorld* world = WorldOf(scene);
		if (!world || !hit.Moves) return false;
		Entity of = hit.Of;
		m_Mass = 0.0f;
		switch (hit.Is) {
			case Hit::Kind::Body:
				m_Pull.Take(*world, *hit.Body, hit.Point);
				m_Mass = m_Pull.Mass();
				break;
			case Hit::Kind::Soft: {
				const SoftBody* body = of && of.HasComponent<SoftBodyComponent>() ? SoftBodySystem::BodyIn(of.GetComponent<SoftBodyComponent>()) : nullptr;
				if (!body || body->Position.empty()) return false;
				// A handful: the nearest points
				std::vector<std::pair<float, uint32_t>> near_;
				for (uint32_t i = 0; i < body->Position.size(); i++) near_.emplace_back(glm::distance(body->Position[i], hit.Point), i);
				const size_t count = std::min(near_.size(), std::max<size_t>(8, near_.size() / 12));
				std::partial_sort(near_.begin(), near_.begin() + count, near_.end());
				glm::vec3 middle(0.0f);
				m_Points.clear();
				for (size_t i = 0; i < count; i++) { m_Points.push_back(near_[i].second); middle += body->Position[near_[i].second]; }
				m_Offset = hit.Point - middle / static_cast<float>(count);
				m_Mass = body->Mass();
				break;
			}
			case Hit::Kind::Cloth:
				if (!ClothSystem::Hold(of.GetComponent<ClothComponent>(), hit.Point)) return false;
				break;
			case Hit::Kind::Cable:
				if (!CableSystem::Hold(of.GetComponent<CableComponent>(), hit.Point)) return false;
				break;
			case Hit::Kind::Nothing: return false;
		}
		m_Kind = hit.Is;
		m_Scene = &scene;
		m_Held = hit.Of;
		m_At = m_Target = hit.Point;
		scene.GetSystem<PhysicsSystem3D>()->AddTick(this);
		return true;
	}

	void PhysicsGrab::MoveTo(const glm::vec3& point) {
		m_Target = m_Pull.Target = point;
		if (m_Kind == Hit::Kind::Soft && !m_Scene->IsEntityValid(m_Held)) Drop();
		if (m_Kind == Hit::Kind::Cable) {
			if (!m_Scene->IsEntityValid(m_Held) || !m_Held.HasComponent<CableComponent>() || !CableSystem::MoveHeld(m_Held.GetComponent<CableComponent>(), point, m_At)) Drop();
			return;
		}
		if (m_Kind != Hit::Kind::Cloth) return;
		if (!m_Scene->IsEntityValid(m_Held) || !m_Held.HasComponent<ClothComponent>() || !ClothSystem::MoveHeld(m_Held.GetComponent<ClothComponent>(), point, m_At)) Drop();
	}

	void PhysicsGrab::SetSpin(const glm::vec3& radiansPerSecond) { m_Pull.Spin = radiansPerSecond; }

	void PhysicsGrab::Drop() {
		if (!m_Scene) return;
		if (m_Kind == Hit::Kind::Cloth && m_Scene->IsEntityValid(m_Held) && m_Held.HasComponent<ClothComponent>()) ClothSystem::LetGo(m_Held.GetComponent<ClothComponent>());
		if (m_Kind == Hit::Kind::Cable && m_Scene->IsEntityValid(m_Held) && m_Held.HasComponent<CableComponent>()) CableSystem::LetGo(m_Held.GetComponent<CableComponent>());
		m_Pull.Drop();
		if (auto* physics = m_Scene->GetSystem<PhysicsSystem3D>()) physics->RemoveTick(this);
		m_Kind = Hit::Kind::Nothing;
		m_Scene = nullptr;
		m_Held = {};
	}

	// (Never dropped from inside a step: the list of ticks is being walked. The next MoveTo, or who holds it, sees it)
	void PhysicsGrab::BeforeStep(btDiscreteDynamicsWorld& world, float dt) {
		if (m_Kind == Hit::Kind::Body) m_Pull.Begin(world, dt);
		else if (m_Kind == Hit::Kind::Soft) PullSoft(dt);
	}

	void PhysicsGrab::AfterStep(btDiscreteDynamicsWorld& world, float dt) { m_Pull.End(world); }

	void PhysicsGrab::PullSoft(float dt) {
		if (!m_Scene->IsEntityValid(m_Held) || !m_Held.HasComponent<SoftBodyComponent>()) return;
		auto& component = m_Held.GetComponent<SoftBodyComponent>();
		const SoftBody* body = SoftBodySystem::BodyIn(component);
		if (!body || m_Points.empty() || *std::max_element(m_Points.begin(), m_Points.end()) >= body->Position.size()) return;
		glm::vec3 middle(0.0f), velocity(0.0f);
		for (uint32_t p : m_Points) { middle += body->Position[p]; velocity += body->Velocity[p]; }
		middle /= static_cast<float>(m_Points.size());
		velocity /= static_cast<float>(m_Points.size());
		m_At = middle + m_Offset;
		const glm::vec3 change = Shorten(Shorten((m_Target - m_At) * kSoftFollow, kSoftSpeed) - velocity, kSoftPull * dt);
		m_Change.assign(body->Position.size(), glm::vec3(0.0f));
		for (uint32_t p : m_Points) m_Change[p] = change;
		SoftBodySystem::PushPoints(component, m_Change);
	}

	bool PhysicsGrab::Strike(Scene& scene, const Hit& hit, const glm::vec3& impulse, float speed) {
		if (!WorldOf(scene)) return false;
		Entity entity = hit.Of;
		if (hit.Is == Hit::Kind::Soft) return entity && entity.HasComponent<SoftBodyComponent>() && SoftBodySystem::Push(entity.GetComponent<SoftBodyComponent>(), hit.Point, impulse, 0.3f);
		if (hit.Is == Hit::Kind::Cloth) { ClothSystem::Push(entity.GetComponent<ClothComponent>(), hit.Point, impulse, 0.3f); return true; }
		// (a rope weighs little: it goes at the speed of the blow)
		if (hit.Is == Hit::Kind::Cable) { CableSystem::Push(entity.GetComponent<CableComponent>(), hit.Point, Shorten(impulse, speed), 0.4f); return true; }
		if (hit.Is != Hit::Kind::Body || !hit.Body) return false;
		const bool breaks = entity && entity.HasComponent<DestructibleComponent>();
		const bool inPieces = breaks && DestructionSystem::StatusOf(entity.GetComponent<DestructibleComponent>()).Broken;
		// (pieces: DestructionSystem pushes the one that was hit)
		if (hit.Moves && !inPieces) {
			hit.Body->activate(true);
			hit.Body->applyImpulse(Bt(Shorten(impulse, speed / hit.Body->getInvMass())), Bt(hit.Point) - hit.Body->getCenterOfMassPosition());
		}
		if (breaks) if (auto* destruction = scene.GetSystem<DestructionSystem>()) destruction->Hit(entity, hit.Point, impulse);
		return hit.Moves || breaks;
	}

}
