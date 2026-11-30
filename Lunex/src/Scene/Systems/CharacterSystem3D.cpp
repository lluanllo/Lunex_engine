#include "stpch.h"
#include "CharacterSystem3D.h"

#include "Physics/Physics.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }

		// The capsule in the world: a kinematic body, so that dynamic ones feel it
		struct Capsule {
			std::unique_ptr<btCapsuleShape> Shape, Sweep;   // Sweep: a little thinner, so that it never starts inside what it touches
			std::unique_ptr<btRigidBody> Body;
		};
		Capsule* Of(CharacterController3DComponent& c) { return static_cast<Capsule*>(c.RuntimeController); }
		btDiscreteDynamicsWorld* World() {
			PhysicsWorld* w = PhysicsCore::Get().GetWorld();
			return w ? w->GetDynamicsWorld() : nullptr;
		}

		struct SweepHit : btCollisionWorld::ClosestConvexResultCallback {
			const btCollisionObject* Self;
			SweepHit(const btVector3& from, const btVector3& to, const btCollisionObject* self) : ClosestConvexResultCallback(from, to), Self(self) {}
			bool needsCollision(btBroadphaseProxy* proxy) const override {
				auto* o = static_cast<btCollisionObject*>(proxy->m_clientObject);
				return o != Self && o->hasContactResponse() && ClosestConvexResultCallback::needsCollision(proxy);
			}
			btScalar addSingleResult(btCollisionWorld::LocalConvexResult& r, bool worldNormal) override {
				// (surfaces that the capsule is already leaving do not stop it)
				const btVector3 n = worldNormal ? r.m_hitNormalLocal : r.m_hitCollisionObject->getWorldTransform().getBasis() * r.m_hitNormalLocal;
				if (n.dot(m_convexToWorld - m_convexFromWorld) >= -1e-6f) return 1.0f;
				return ClosestConvexResultCallback::addSingleResult(r, worldNormal);
			}
		};
		struct Touch {
			bool Hit = false;
			float Fraction = 1.0f;
			glm::vec3 Normal{ 0.0f }, Point{ 0.0f };
			const btCollisionObject* Object = nullptr;
		};
		Touch SweepCapsule(const Capsule& r, const glm::vec3& from, const glm::vec3& to) {
			Touch t;
			const glm::vec3 d = to - from;
			if (glm::dot(d, d) < 1e-12f) return t;
			btTransform a = btTransform::getIdentity(), b = btTransform::getIdentity();
			a.setOrigin(Bt(from));
			b.setOrigin(Bt(to));
			SweepHit hit(a.getOrigin(), b.getOrigin(), r.Body.get());
			World()->convexSweepTest(r.Sweep.get(), a, b, hit, 0.0f);
			if (!hit.hasHit()) return t;
			t.Hit = true;
			t.Fraction = hit.m_closestHitFraction;
			t.Normal = Glm(hit.m_hitNormalWorld);
			t.Point = Glm(hit.m_hitPointWorld);
			t.Object = hit.m_hitCollisionObject;
			return t;
		}
		// How much what is around pushes the capsule out
		struct Overlap : btCollisionWorld::ContactResultCallback {
			const btCollisionObject* Self = nullptr;
			glm::vec3 Push{ 0.0f };
			float Deepest = 0.0f;
			bool needsCollision(btBroadphaseProxy* proxy) const override {
				auto* o = static_cast<btCollisionObject*>(proxy->m_clientObject);
				return o != Self && o->hasContactResponse() && ContactResultCallback::needsCollision(proxy);
			}
			btScalar addSingleResult(btManifoldPoint& p, const btCollisionObjectWrapper* a, int, int, const btCollisionObjectWrapper*, int, int) override {
				const float depth = -p.getDistance();
				if (depth <= Deepest) return 0.0f;
				Deepest = depth;
				Push = Glm(p.m_normalWorldOnB) * (a->getCollisionObject() == Self ? depth : -depth);
				return 0.0f;
			}
		};
	}

	void CharacterSystem3D::OnRuntimeStart(SceneMode mode) {
		if (!IsActiveInMode(mode) || !m_Context || !m_Context->Registry || m_Running) return;
		m_Running = true;
		m_Context->Registry->on_destroy<CharacterController3DComponent>().connect<&CharacterSystem3D::OnDestroyed>(this);
	}

	void CharacterSystem3D::OnRuntimeStop() {
		if (!m_Running || !m_Context || !m_Context->Registry) return;
		m_Running = false;
		auto& registry = *m_Context->Registry;
		registry.on_destroy<CharacterController3DComponent>().disconnect<&CharacterSystem3D::OnDestroyed>(this);
		for (auto e : registry.view<CharacterController3DComponent>()) Destroy(registry.get<CharacterController3DComponent>(e));
	}

	void CharacterSystem3D::OnDestroyed(entt::registry& registry, entt::entity e) { Destroy(registry.get<CharacterController3DComponent>(e)); }

	void CharacterSystem3D::Destroy(CharacterController3DComponent& c) {
		Capsule* r = Of(c);
		if (!r) return;
		if (btDiscreteDynamicsWorld* world = World()) world->removeRigidBody(r->Body.get());
		delete r;
		c.RuntimeController = nullptr;
	}

	void CharacterSystem3D::Create(entt::entity e) {
		auto& c = m_Context->Registry->get<CharacterController3DComponent>(e);
		const auto& t = m_Context->Registry->get<TransformComponent>(e);
		const float radius = std::max(c.Radius, 0.05f), skin = std::clamp(c.SkinWidth, 0.005f, radius * 0.5f);
		const float straight = std::max(c.Height - 2.0f * radius, 0.01f);
		auto* r = new Capsule();
		r->Shape = std::make_unique<btCapsuleShape>(radius, straight);
		r->Sweep = std::make_unique<btCapsuleShape>(radius - skin * 0.5f, straight);
		btRigidBody::btRigidBodyConstructionInfo info(0.0f, nullptr, r->Shape.get());
		info.m_startWorldTransform.setIdentity();
		info.m_startWorldTransform.setOrigin(Bt(t.Translation));
		info.m_friction = 0.0f;
		r->Body = std::make_unique<btRigidBody>(info);
		r->Body->setCollisionFlags(r->Body->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
		r->Body->setActivationState(DISABLE_DEACTIVATION);
		r->Body->setUserPointer(reinterpret_cast<void*>(static_cast<intptr_t>(e)));
		World()->addRigidBody(r->Body.get());
		c.RuntimeController = r;
		c.LastSynced = t.Translation;
	}

	void CharacterSystem3D::Step(CharacterController3DComponent& c, glm::vec3& position, float dt) {
		Capsule& r = *Of(c);
		btDiscreteDynamicsWorld* world = World();
		const float skin = std::clamp(c.SkinWidth, 0.005f, c.Radius * 0.5f), walkable = std::cos(glm::radians(std::clamp(c.MaxSlopeAngle, 0.0f, 89.0f)));
		const glm::vec3 up(0.0f, 1.0f, 0.0f);
		auto place = [&](const glm::vec3& p) {
			btTransform x = r.Body->getWorldTransform();
			x.setOrigin(Bt(p));
			r.Body->setWorldTransform(x);
		};

		// Standing on something that moves: along with it
		if (c.IsGrounded) position += c.GroundVelocity * dt;

		// Out of whatever moved into it
		for (int i = 0; i < 4; i++) {
			place(position);
			Overlap o;
			o.Self = r.Body.get();
			world->contactTest(r.Body.get(), o);
			if (o.Deepest <= skin * 0.25f) break;
			position += o.Push * 1.02f;
		}

		// ---- Velocity ----
		const float grip = 1.0f - std::exp(-(c.IsGrounded ? c.GroundAcceleration : c.AirAcceleration) * dt);
		c.Velocity.x += (c.MoveInput.x - c.Velocity.x) * grip;
		c.Velocity.z += (c.MoveInput.z - c.Velocity.z) * grip;
		bool jumped = false;
		if (c.JumpRequest > 0.0f && c.SinceGround < c.CoyoteTime) {
			// (what it jumped from keeps carrying it)
			c.Velocity.x += c.GroundVelocity.x;
			c.Velocity.z += c.GroundVelocity.z;
			c.Velocity.y = c.JumpRequest + std::max(c.GroundVelocity.y, 0.0f);
			c.SinceGround = 1e3f;
			c.IsGrounded = false;
			c.JumpRequest = 0.0f;
			jumped = true;
		}
		else if (c.IsGrounded && c.Velocity.y < 0.0f) c.Velocity.y = 0.0f;
		if (!c.IsGrounded) c.Velocity += Glm(world->getGravity()) * (c.GravityScale * dt);
		c.Velocity.y = std::max(c.Velocity.y, -60.0f);

		// ---- Collide and slide ----
		auto push = [&](const Touch& t) {
			auto* body = const_cast<btRigidBody*>(btRigidBody::upcast(t.Object));
			if (!body || body->isStaticOrKinematicObject()) return;
			const glm::vec3 n = -t.Normal;
			const float closing = glm::dot(c.Velocity - Glm(body->getLinearVelocity()), n);
			if (closing <= 0.0f) return;
			// Like somebody of PushMass: light things move at once, heavy ones hardly
			const float mass = 1.0f / std::max(static_cast<float>(body->getInvMass()), 1e-6f), j = closing * (mass * c.PushMass) / (mass + c.PushMass);
			body->activate();
			body->applyImpulse(Bt(glm::vec3(n.x, std::min(n.y, 0.0f) * 0.3f, n.z) * (j * 0.5f)), Bt(t.Point) - body->getCenterOfMassPosition());
		};
		auto slide = [&](glm::vec3 from, glm::vec3 move, bool walls) {
			const glm::vec3 wanted = move;
			glm::vec3 firstNormal(0.0f);
			for (int i = 0; i < 5 && glm::dot(move, move) > 1e-10f; i++) {
				const Touch t = SweepCapsule(r, from, from + move);
				if (!t.Hit) return from + move;
				const float length = glm::length(move), safe = std::max(t.Fraction * length - 0.002f, 0.0f);
				from += move * (safe / length);
				push(t);
				glm::vec3 n = t.Normal;
				// What is too steep to walk on is a wall
				if (walls && n.y > 0.0f && n.y < walkable) {
					n.y = 0.0f;
					n = glm::dot(n, n) > 1e-6f ? glm::normalize(n) : t.Normal;
				}
				glm::vec3 left = move * (1.0f - safe / length);
				left -= n * std::min(glm::dot(left, n), 0.0f);
				// In a corner: along the crease
				if (i > 0 && glm::dot(left, firstNormal) < 0.0f) {
					const glm::vec3 crease = glm::cross(firstNormal, n);
					const float l2 = glm::dot(crease, crease);
					left = l2 > 1e-6f ? crease * (glm::dot(left, crease) / l2) : glm::vec3(0.0f);
				}
				else firstNormal = n;
				c.Velocity -= n * std::min(glm::dot(c.Velocity, n), 0.0f);
				// Never back against where it wanted to go
				if (glm::dot(left, wanted) <= 0.0f) break;
				move = left;
			}
			return from;
		};

		const bool wasGrounded = c.IsGrounded;
		const glm::vec3 start = position, before = c.Velocity;
		glm::vec3 horizontal(c.Velocity.x * dt, 0.0f, c.Velocity.z * dt);
		const glm::vec3 flat = horizontal;
		if (wasGrounded && c.GroundNormal.y > 1e-3f) horizontal.y = -(horizontal.x * c.GroundNormal.x + horizontal.z * c.GroundNormal.z) / c.GroundNormal.y;   // along the slope
		position = slide(position, horizontal, true);
		const glm::vec3 got(position.x - start.x, 0.0f, position.z - start.z);
		if (wasGrounded && c.StepHeight > 0.0f && glm::dot(flat, flat) > 1e-10f && glm::dot(got, got) < glm::dot(flat, flat) * 0.9f) {
			// Blocked: up, forward, down
			const glm::vec3 after = c.Velocity;
			c.Velocity = before;
			const Touch ceiling = SweepCapsule(r, start, start + up * c.StepHeight);
			const float rise = c.StepHeight * (ceiling.Hit ? std::max(ceiling.Fraction - 0.02f, 0.0f) : 1.0f);
			const glm::vec3 p = slide(start + up * rise, flat, true);
			const Touch ground = SweepCapsule(r, p, p - up * (rise + skin));
			const glm::vec3 moved(p.x - start.x, 0.0f, p.z - start.z);
			if (ground.Hit && ground.Normal.y > 0.35f && glm::dot(moved, moved) > glm::dot(got, got) * 1.05f + 1e-10f) {
				position = p - up * std::max(ground.Fraction * (rise + skin) - 0.002f, 0.0f);
				c.Velocity.y = 0.0f;
			}
			else c.Velocity = after;
		}
		if (!wasGrounded || jumped) position = slide(position, up * (c.Velocity.y * dt), false);

		// ---- Ground ----
		c.IsGrounded = false;
		if (!(c.Velocity.y > 0.05f && !wasGrounded) && !jumped) {
			const float reach = skin + (wasGrounded ? c.StepHeight : 0.02f);   // down stairs and slopes it stays on them
			const Touch t = SweepCapsule(r, position, position - up * reach);
			if (t.Hit) {
				glm::vec3 n = t.Normal;
				if (n.y < walkable) {
					// The edge of a step gives a slanted normal: what is right below?
					btCollisionWorld::ClosestRayResultCallback ray(Bt(t.Point + up * 0.05f), Bt(t.Point - up * 0.1f));
					world->rayTest(ray.m_rayFromWorld, ray.m_rayToWorld, ray);
					if (ray.hasHit() && ray.m_collisionObject != r.Body.get()) n = Glm(ray.m_hitNormalWorld);
				}
				if (n.y >= walkable) {
					c.IsGrounded = true;
					c.GroundNormal = n;
					position -= up * std::max(t.Fraction * reach - 0.002f, 0.0f);
					c.Velocity.y = 0.0f;
					const auto* body = btRigidBody::upcast(t.Object);
					c.GroundVelocity = body && body->isKinematicObject() ? Glm(body->getVelocityInLocalPoint(Bt(t.Point) - body->getCenterOfMassPosition())) : glm::vec3(0.0f);
					// Its weight on what it stands on
					if (body && !body->isStaticOrKinematicObject()) {
						auto* moving = const_cast<btRigidBody*>(body);
						moving->activate();
						moving->applyImpulse(world->getGravity() * (c.PushMass * 0.5f * dt), Bt(t.Point) - moving->getCenterOfMassPosition());
					}
				}
			}
		}
		if (!c.IsGrounded && !jumped) c.GroundVelocity = glm::vec3(0.0f);
		c.SinceGround = c.IsGrounded ? 0.0f : c.SinceGround + dt;
		place(position);
	}

	void CharacterSystem3D::OnUpdate(Timestep ts, SceneMode mode) {
		if (!IsActiveInMode(mode) || !m_Running || !World()) return;
		const float dt = static_cast<float>(ts);
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<TransformComponent, CharacterController3DComponent>()) {
			auto& c = registry.get<CharacterController3DComponent>(e);
			auto& t = registry.get<TransformComponent>(e);
			if (!c.RuntimeController) Create(e);
			// Moved by a script (a teleport): nothing is pushed on the way
			if (glm::length(t.Translation - c.LastSynced) > 1e-4f) {
				c.Velocity = c.GroundVelocity = glm::vec3(0.0f);
				c.IsGrounded = false;
			}
			if (dt > 0.0f) {
				// The same movement at any frame rate
				float left = std::min(dt, 0.1f);
				glm::vec3 p = t.Translation;
				while (left > 1e-6f) {
					const float step = std::min(left, 1.0f / 60.0f);
					Step(c, p, step);
					left -= step;
				}
				t.Translation = p;
				c.JumpRequest = 0.0f;
				c.MoveInput = glm::vec3(0.0f);   // asked for again every frame
			}
			c.LastSynced = t.Translation;
		}
	}

}
