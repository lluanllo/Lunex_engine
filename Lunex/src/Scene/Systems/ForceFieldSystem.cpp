#include "stpch.h"
#include "ForceFieldSystem.h"

#include "Physics/BodyOwner.h"
#include "Physics/BulletPhysics.h"
#include "Scene/Components.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kSheltered = 0.08f;    // share of the wind that is left behind a wall
		constexpr float kWakes = 0.4f;         // m/s2 that wake a body up
		constexpr float kMostChange = 4.0f;    // m/s, what the air on a face may change a body by in a step

		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { static_cast<float>(v.x()), static_cast<float>(v.y()), static_cast<float>(v.z()) }; }

		// The first still thing on a way
		struct WallCallback : btCollisionWorld::ClosestRayResultCallback {
			using ClosestRayResultCallback::ClosestRayResultCallback;
			bool needsCollision(btBroadphaseProxy* proxy) const override {
				const auto* object = static_cast<const btCollisionObject*>(proxy->m_clientObject);
				return object->isStaticOrKinematicObject() && object->hasContactResponse();
			}
		};

		bool Sheltered(const ForceField& field, const glm::vec3& at, btDiscreteDynamicsWorld& world) {
			float distance;
			const glm::vec3 to = at + field.From(at, distance) * distance;
			if (distance < 0.05f) return false;
			WallCallback hit(Bt(at), Bt(to));
			world.rayTest(hit.m_rayFromWorld, hit.m_rayToWorld, hit);
			return hit.hasHit();
		}

		uint32_t ActsOf(const ForceFieldComponent& c) {
			return (c.OnBodies ? ForceField::Bodies : 0u) | (c.OnCloth ? ForceField::Cloth : 0u) | (c.OnSoft ? ForceField::Soft : 0u)
				| (c.OnParticles ? ForceField::Particles : 0u) | (c.OnGas ? ForceField::Gas : 0u) | (c.OnWater ? ForceField::Water : 0u) | (c.OnGround ? ForceField::Ground : 0u)
				| (c.OnPlants ? ForceField::Plants : 0u);
		}
	}

	void ForceFieldSystem::OnRuntimeStart(SceneMode) {
		if (!m_Context || !m_Context->OwningScene) return;
		if (auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>()) physics->AddTick(this);
	}

	void ForceFieldSystem::OnRuntimeStop() {
		if (!m_Context || !m_Context->OwningScene) return;
		if (auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>()) physics->RemoveTick(this);
	}

	void ForceFieldSystem::OnUpdate(Timestep ts, SceneMode) {
		if (!m_Context || !m_Context->Registry) return;
		for (auto [e, field] : m_Context->Registry->view<ForceFieldComponent>().each()) if (field.Enabled) field.Time += static_cast<double>(static_cast<float>(ts));
	}

	ForceFields ForceFieldSystem::Gather(Scene& scene, uint32_t what) {
		ForceFields out;
		for (auto id : scene.GetAllEntitiesWith<ForceFieldComponent>()) {
			Entity e{ id, &scene };
			const auto& c = e.GetComponent<ForceFieldComponent>();
			const uint32_t acts = ActsOf(c);
			if (!c.Enabled || !(acts & what) || scene.IsHidden(id)) continue;
			glm::mat4 world = scene.GetWorldTransform(e);
			// (flat on one side: it would have no inside)
			for (int i = 0; i < 3; i++) if (glm::length(glm::vec3(world[i])) < 1e-4f) world[i] = glm::vec4(glm::vec3(i == 0, i == 1, i == 2) * 1e-3f, 0.0f);
			ForceField f;
			const bool turns = c.Kind == ForceFieldComponent::FieldKind::Vortex;
			f.Data.ToArea = glm::inverse(world);
			f.Data.Axis = glm::vec4(turns ? glm::normalize(glm::vec3(world[1])) : -glm::normalize(glm::vec3(world[2])), static_cast<float>(c.Kind));
			f.Data.Middle = glm::vec4(glm::vec3(world[3]), static_cast<float>(c.Area));
			f.Data.Power = glm::vec4(c.Strength, c.Pull, c.Lift, std::clamp(c.Falloff, 0.0f, 1.0f));
			// (the sines of its gusts repeat late enough: a float keeps the seconds of some hours)
			f.Data.Gust = glm::vec4(std::max(c.Gusts, 0.0f), 1.0f / std::max(c.DetailSize, 0.05f), static_cast<float>(std::fmod(c.Time, 7200.0)), 0.0f);
			f.Acts = acts;
			f.Grip = std::max(c.Grip, 0.0f);
			f.StoppedByWalls = c.StoppedByWalls;
			if (c.Area != ForceFieldComponent::FieldArea::Everywhere) {
				const glm::vec3 half = 0.5f * (glm::abs(glm::vec3(world[0])) + glm::abs(glm::vec3(world[1])) + glm::abs(glm::vec3(world[2])));
				f.Min = glm::vec3(world[3]) - half;
				f.Max = glm::vec3(world[3]) + half;
			}
			out.Items.push_back(f);
		}
		return out;
	}

	ForceFields ForceFieldSystem::For(const ForceFields& fields, uint32_t what, const glm::vec3& min, const glm::vec3& max, btDiscreteDynamicsWorld* world) {
		ForceFields out = fields.Near(what, min, max);
		if (world)
			for (ForceField& f : out.Items)
				if (f.StoppedByWalls && Sheltered(f, 0.5f * (min + max), *world)) { f.Data.Power.x *= kSheltered; f.Data.Power.y *= kSheltered; f.Data.Power.z *= kSheltered; }
		return out;
	}

	FieldEffect ForceFieldSystem::At(Scene& scene, const glm::vec3& point, uint32_t what) { return Gather(scene, what).At(point); }

	void ForceFieldSystem::BeforeStep(btDiscreteDynamicsWorld& world, float dt) {
		const ForceFields fields = Gather(*m_Context->OwningScene, ForceField::Bodies);
		if (fields.Empty()) return;
		auto& bodies = world.getNonStaticRigidBodies();
		for (int b = 0; b < bodies.size(); b++) {
			btRigidBody* body = bodies[b];
			if (body->isStaticOrKinematicObject() || BodyOwner::IsSoft(body) || BodyOwner::IsHitBox(body) || body->getInvMass() <= 0.0f) continue;
			btVector3 lo, hi;
			body->getAabb(lo, hi);
			const glm::vec3 min = Glm(lo), max = Glm(hi);
			const btTransform& place = body->getCenterOfMassTransform();
			const glm::vec3 center = Glm(place.getOrigin());
			const float mass = 1.0f / static_cast<float>(body->getInvMass());

			// Its box, at rest: six faces for the wind to push on
			btVector3 boxLo, boxHi;
			glm::vec3 half(0.0f), middle(0.0f);
			bool boxed = false;
			glm::vec3 even(0.0f);              // impulse on all of it
			float thick = 0.0f;
			struct Kick { glm::vec3 At, Impulse; } kicks[6];
			for (Kick& k : kicks) k = { glm::vec3(0.0f), glm::vec3(0.0f) };
			for (const ForceField& f : fields.Items) {
				if (glm::any(glm::greaterThan(f.Min, max)) || glm::any(glm::lessThan(f.Max, min))) continue;
				if (!boxed) {
					body->getCollisionShape()->getAabb(btTransform::getIdentity(), boxLo, boxHi);
					half = 0.5f * Glm(boxHi - boxLo);
					middle = 0.5f * Glm(boxHi + boxLo);
					boxed = true;
				}
				const float share = f.StoppedByWalls && Sheltered(f, center, world) ? kSheltered : 1.0f;
				const FieldEffect at = ForceFields::Of(f, center);
				even += at.Push * (share * mass * dt);
				thick += at.Thick;
				// (a whirlwind keeps what it turns: the pull its middle has, as much as the turn asks for)
				if (static_cast<ForceField::Kind>(static_cast<int>(f.Data.Axis.w)) == ForceField::Kind::Vortex && at.Blow > 0.0f) {
					const glm::vec3 axis(f.Data.Axis), to = center - glm::vec3(f.Data.Middle), out = to - axis * glm::dot(to, axis);
					const float r = glm::length(out);
					if (r > 0.1f) {
						const float turning = glm::dot(Glm(body->getLinearVelocity()), glm::cross(axis, out / r));
						even -= out / r * (std::min(turning * turning / r, 150.0f) * share * mass * dt);
					}
				}
				for (int i = 0; i < 6; i++) {
					const int axis = i / 2;
					glm::vec3 n(0.0f);
					n[axis] = i & 1 ? 1.0f : -1.0f;
					const glm::vec3 point = Glm(place * Bt(middle + n * half));
					FieldEffect air = ForceFields::Of(f, point);
					if (air.Blow <= 0.0f) continue;
					air.Air *= share;
					const glm::vec3 normal = Glm(place.getBasis() * Bt(n));
					const float area = 4.0f * half[(axis + 1) % 3] * half[(axis + 2) % 3];
					const glm::vec3 speed = Glm(body->getVelocityInLocalPoint(Bt(point - center)));
					kicks[i].At = point - center;
					kicks[i].Impulse += AirOnFace(air, speed, normal, area, dt) * f.Grip;
				}
			}
			if (!boxed) continue;
			glm::vec3 all = even;
			for (const Kick& k : kicks) all += k.Impulse;
			const float change = glm::length(all) / mass;
			if (change <= 0.0f && thick <= 0.0f) continue;
			if (!body->isActive()) {
				if (change < kWakes * dt) continue;
				body->activate(true);
			}
			if (even != glm::vec3(0.0f)) body->applyCentralImpulse(Bt(even));
			// (something light would shoot past the speed of the wind in one step)
			const float most = 0.5f * mass * kMostChange;
			for (const Kick& k : kicks) {
				const float size = glm::length(k.Impulse);
				if (size > 0.0f) body->applyImpulse(Bt(size > most ? k.Impulse * (most / size) : k.Impulse), Bt(k.At));
			}
			if (thick > 0.0f) {
				const float keep = std::exp(-thick * dt);
				body->setLinearVelocity(body->getLinearVelocity() * keep);
				body->setAngularVelocity(body->getAngularVelocity() * keep);
			}
		}
	}

}
