#include "stpch.h"
#include "CharacterSystem3D.h"

#include "Physics/Physics.h"
#include "Physics/PhysicsLayers.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Systems/SoftBodySystem.h"
#include "Scene/Systems/WaterSystem.h"
#include "Scene/Systems/LooseGroundSystem.h"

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

		// What the capsule meets: neither itself, nor the other parts of its entity, nor what said it does not
		// collide with it (the bones of a ragdoll on the character or below it)
		bool Foreign(const btCollisionObject* o, const btCollisionObject* self) {
			return o != self && !BodyOwner::Same(o, self) && !BodyOwner::IsLooseTop(o) && o->checkCollideWith(self) && self->checkCollideWith(o);
		}

		// The layers the capsule collides with
		template<typename Callback>
		void TakeFilter(Callback& callback, const btCollisionObject* self) {
			if (const btBroadphaseProxy* proxy = self->getBroadphaseHandle()) {
				callback.m_collisionFilterGroup = proxy->m_collisionFilterGroup;
				callback.m_collisionFilterMask = proxy->m_collisionFilterMask;
			}
		}

		// The soft body whose skin it touched
		SoftBodyComponent* SoftOf(entt::registry& registry, const btCollisionObject* o) {
			if (!BodyOwner::IsSoft(o)) return nullptr;
			const entt::entity owner = BodyOwner::Of(o);
			return registry.valid(owner) ? registry.try_get<SoftBodyComponent>(owner) : nullptr;
		}

		struct SweepHit : btCollisionWorld::ClosestConvexResultCallback {
			const btCollisionObject* Self;
			SweepHit(const btVector3& from, const btVector3& to, const btCollisionObject* self) : ClosestConvexResultCallback(from, to), Self(self) { TakeFilter(*this, self); }
			bool needsCollision(btBroadphaseProxy* proxy) const override {
				auto* o = static_cast<btCollisionObject*>(proxy->m_clientObject);
				return Foreign(o, Self) && o->hasContactResponse() && ClosestConvexResultCallback::needsCollision(proxy);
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
			float Deepest = 0.0f, Side = 0.0f;   // Side: how far into a wall it may be
			bool needsCollision(btBroadphaseProxy* proxy) const override {
				auto* o = static_cast<btCollisionObject*>(proxy->m_clientObject);
				return Foreign(o, Self) && o->hasContactResponse() && ContactResultCallback::needsCollision(proxy);
			}
			btScalar addSingleResult(btManifoldPoint& p, const btCollisionObjectWrapper* a, int, int, const btCollisionObjectWrapper*, int, int) override {
				const float depth = -p.getDistance();
				if (depth <= Deepest || (depth <= Side && std::abs(p.m_normalWorldOnB.y()) < 0.7f)) return 0.0f;
				Deepest = depth;
				Push = Glm(p.m_normalWorldOnB) * (a->getCollisionObject() == Self ? depth : -depth);
				return 0.0f;
			}
		};
	}

	// The contact is on the edge of something: what is on top of it, a little further in?
	static bool InWorld(const btCollisionObject* o) {
		const auto& all = World()->getCollisionObjectArray();
		for (int i = 0; i < all.size(); i++) if (all[i] == o) return true;
		return false;
	}
	static btTransform PoseOf(const TransformComponent& t) {
		const glm::quat q(t.Rotation);
		return btTransform(btQuaternion(q.x, q.y, q.z, q.w), Bt(t.Translation));
	}
	// (Only if it is not higher than `highest`: higher than a step is a wall)
	static bool EdgeNormal(const btCollisionObject* self, const Touch& t, float highest, glm::vec3& normal) {
		glm::vec3 in(-t.Normal.x, 0.0f, -t.Normal.z);
		in = glm::dot(in, in) > 1e-8f ? glm::normalize(in) * 0.04f : glm::vec3(0.0f);
		struct Ray : btCollisionWorld::ClosestRayResultCallback {
			const btCollisionObject* Self;
			Ray(const btVector3& from, const btVector3& to, const btCollisionObject* self) : ClosestRayResultCallback(from, to), Self(self) { TakeFilter(*this, self); }
			bool needsCollision(btBroadphaseProxy* proxy) const override {
				return Foreign(static_cast<btCollisionObject*>(proxy->m_clientObject), Self) && ClosestRayResultCallback::needsCollision(proxy);
			}
		} ray(Bt(t.Point + in + glm::vec3(0.0f, 0.06f, 0.0f)), Bt(t.Point + in - glm::vec3(0.0f, 0.1f, 0.0f)), self);
		World()->rayTest(ray.m_rayFromWorld, ray.m_rayToWorld, ray);
		if (!ray.hasHit() || ray.m_hitPointWorld.y() > highest) return false;
		normal = Glm(ray.m_hitNormalWorld);
		return true;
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

	btRigidBody* CharacterSystem3D::BodyOf(CharacterController3DComponent& c) { return Of(c) ? Of(c)->Body.get() : nullptr; }

	bool CharacterSystem3D::SetHeight(Entity entity, float height) {
		if (!entity || !entity.HasComponent<CharacterController3DComponent>()) return false;
		auto& c = entity.GetComponent<CharacterController3DComponent>();
		const float radius = std::max(c.Radius, 0.05f);
		height = std::max(height, 2.0f * radius);
		const float change = (height - std::max(c.Height, 2.0f * radius)) * 0.5f;
		Capsule* r = Of(c);
		btDiscreteDynamicsWorld* world = World();
		if (std::abs(change) < 1e-5f) return true;
		Scene& scene = *entity.GetScene();
		const glm::vec3 at = scene.GetWorldPose(entity).Translation;
		if (r && world) {
			// (the growth is all at the top)
			if (change > 0.0f && SweepCapsule(*r, at, at + glm::vec3(0.0f, change * 2.0f, 0.0f)).Hit) return false;
			const float skin = std::clamp(c.SkinWidth, 0.005f, radius * 0.5f), straight = std::max(height - 2.0f * radius, 0.01f);
			world->removeRigidBody(r->Body.get());
			auto shape = std::make_unique<btCapsuleShape>(radius, straight);
			r->Body->setCollisionShape(shape.get());
			r->Shape = std::move(shape);
			r->Sweep = std::make_unique<btCapsuleShape>(radius - skin * 0.5f, straight);
			btTransform t = r->Body->getWorldTransform();
			t.setOrigin(Bt(at + glm::vec3(0.0f, change, 0.0f)));
			r->Body->setWorldTransform(t);
			PhysicsLayers::Add(*world, *r->Body, std::clamp(c.Layer, 0, PhysicsLayers::kCount - 1));
		}
		c.Height = height;
		scene.SetWorldPosition(entity, at + glm::vec3(0.0f, change, 0.0f));
		// (not a teleport: it keeps its speed and its ground)
		c.LastSynced += glm::vec3(0.0f, change, 0.0f);
		c.GroundPoint.y += change;
		c.GroundLocal.y += change;
		return true;
	}

	void CharacterSystem3D::SetVelocity(CharacterController3DComponent& c, const glm::vec3& velocity) {
		c.Velocity = velocity;
		if (velocity.y <= 0.05f) return;
		c.IsGrounded = false;
		c.GroundObject = nullptr;
		c.SinceGround = 1e3f;      // (no jump on top of it)
	}

	void CharacterSystem3D::Create(entt::entity e) {
		auto& c = m_Context->Registry->get<CharacterController3DComponent>(e);
		const TransformComponent t = m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene });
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
		BodyOwner::Set(*r->Body, e);
		PhysicsLayers::Add(*World(), *r->Body, std::clamp(c.Layer, 0, PhysicsLayers::kCount - 1));
		c.RuntimeController = r;
		c.LastSynced = t.Translation;
	}

	void CharacterSystem3D::Step(CharacterController3DComponent& c, glm::vec3& position, float dt) {
		Capsule& r = *Of(c);
		btDiscreteDynamicsWorld* world = World();
		entt::registry& registry = *m_Context->Registry;
		const float skin = std::clamp(c.SkinWidth, 0.005f, c.Radius * 0.5f), walkable = std::cos(glm::radians(std::clamp(c.MaxSlopeAngle, 0.0f, 89.0f)));
		const glm::vec3 up(0.0f, 1.0f, 0.0f);
		auto place = [&](const glm::vec3& p) {
			btTransform x = r.Body->getWorldTransform();
			x.setOrigin(Bt(p));
			r.Body->setWorldTransform(x);
		};

		// Out of whatever moved into it
		for (int i = 0; i < 4; i++) {
			place(position);
			Overlap o;
			o.Self = r.Body.get();
			// (what it moves with is thinner by half the skin: pushed back before that touches a step, it would never climb it)
			o.Side = skin * 0.5f + 0.005f;
			TakeFilter(o, o.Self);
			world->contactTest(r.Body.get(), o);
			if (o.Deepest <= skin * 0.25f) break;
			// (out of what it could stand on straight up: along the edge of a step it would go back down)
			const float tilt = o.Push.y / o.Deepest;
			position += tilt > 0.7f ? up * (o.Deepest / tilt * 1.02f) : o.Push * 1.02f;
		}

		// ---- Velocity ----
		// In water: how much of its height is held up when it neither sinks nor rises
		constexpr float kHeadOut = 0.82f;
		const bool wet = c.InWater > 0.0f;
		const bool swims = wet && c.Floats && c.InWater > (c.Swimming ? kHeadOut - 0.12f : kHeadOut);
		if (swims) { c.IsGrounded = false; c.GroundObject = nullptr; }
		const float held = glm::smoothstep(0.2f, kHeadOut, c.InWater);
		const float grip = 1.0f - std::exp(-(c.IsGrounded ? c.GroundAcceleration : std::max(c.AirAcceleration, 5.0f * c.InWater)) * dt);
		// (feet on the bottom hold on against the current, until there is too much of it)
		const glm::vec3 wanted = wet ? c.MoveInput * glm::mix(1.0f, std::max(c.SwimSpeed, 0.0f), held) + c.WaterVelocity * (c.IsGrounded ? held * held : std::min(c.InWater * 2.0f, 1.0f)) : c.MoveInput;
		c.Velocity.x += (wanted.x - c.Velocity.x) * grip;
		c.Velocity.z += (wanted.z - c.Velocity.z) * grip;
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
		else if (c.JumpRequest > 0.0f && swims) {
			// Out of the water, enough to reach a low edge
			c.Velocity.y = std::max(c.Velocity.y, c.JumpRequest * (c.InWater < 0.95f ? 0.85f : 0.45f));
			c.JumpRequest = 0.0f;
		}
		else if (c.IsGrounded && c.Velocity.y < 0.0f) c.Velocity.y = 0.0f;
		if (!c.IsGrounded) {
			const glm::vec3 fall = Glm(world->getGravity()) * c.GravityScale;
			if (wet && c.SwimInput != 0.0f && c.Floats) c.Velocity.y += (c.SwimInput + c.WaterVelocity.y - c.Velocity.y) * grip;   // (it dives, or comes up)
			else c.Velocity += fall * ((c.Floats ? 1.0f - c.InWater / kHeadOut : 1.0f - 0.7f * c.InWater) * dt);
			if (wet) c.Velocity.y += (c.WaterVelocity.y - c.Velocity.y) * (1.0f - std::exp(-3.0f * c.InWater * dt));
		}
		c.Velocity.y = std::max(c.Velocity.y, -60.0f);

		// ---- Collide and slide ----
		auto push = [&](const Touch& t) {
			auto* body = const_cast<btRigidBody*>(btRigidBody::upcast(t.Object));
			const glm::vec3 n = -t.Normal;
			if (auto* soft = SoftOf(registry, t.Object)) {
				glm::vec3 moves(0.0f);
				SoftBodySystem::GetVelocity(*soft, moves);
				// (no more than somebody of that weight can push without slipping)
				const float closing = glm::dot(c.Velocity - moves, n), most = 0.6f * world->getGravity().length() * dt;
				if (closing > 0.0f) SoftBodySystem::Push(*soft, t.Point, n * (std::min(closing, most) * c.PushMass), c.Radius);
				return;
			}
			if (!body || body->isStaticOrKinematicObject()) return;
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
		const float foot = std::max(c.Height, 2.0f * c.Radius) * 0.5f, highest = c.StandHeight + c.StepHeight + 0.03f;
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
			glm::vec3 top = ground.Normal;
			if (ground.Hit && top.y < walkable) EdgeNormal(r.Body.get(), ground, highest, top);
			if (ground.Hit && top.y >= walkable && glm::dot(moved, moved) > glm::dot(got, got) * 1.05f + 1e-10f) {
				position = p - up * std::max(ground.Fraction * (rise + skin) - 0.002f, 0.0f);
				c.Velocity.y = 0.0f;
			}
			else c.Velocity = after;
		}
		if (!wasGrounded || jumped) position = slide(position, up * (c.Velocity.y * dt), false);

		// ---- Ground ----
		c.IsGrounded = false;
		c.Swimming = swims;
		if (!(c.Velocity.y > 0.05f && !wasGrounded) && !jumped && !swims) {
			const float reach = skin + (wasGrounded ? c.StepHeight : 0.02f);   // down stairs and slopes it stays on them
			const Touch t = SweepCapsule(r, position, position - up * reach);
			if (t.Hit) {
				glm::vec3 n = t.Normal;
				if (n.y < walkable) EdgeNormal(r.Body.get(), t, highest, n);   // (the edge of a step gives a slanted one)
				if (n.y >= walkable) {
					if (t.Normal.y >= walkable) c.StandHeight = position.y - std::max(t.Fraction * reach - 0.002f, 0.0f) - foot;   // (not on an edge)
					c.IsGrounded = true;
					c.GroundNormal = n;
					position -= up * std::max(t.Fraction * reach - 0.002f, 0.0f);
					c.Velocity.y = 0.0f;
					const auto* body = btRigidBody::upcast(t.Object);
					c.GroundObject = t.Object;
					// Its weight on what it stands on
					if (auto* soft = SoftOf(registry, t.Object)) SoftBodySystem::Push(*soft, t.Point, Glm(world->getGravity()) * (c.PushMass * dt), c.Radius);
					if (body && !body->isStaticOrKinematicObject()) {
						auto* moving = const_cast<btRigidBody*>(body);
						moving->activate();
						moving->applyImpulse(world->getGravity() * (c.PushMass * 0.5f * dt), Bt(t.Point) - moving->getCenterOfMassPosition());
					}
				}
			}
		}
		if (!c.IsGrounded) { c.GroundObject = nullptr; c.StandHeight = position.y - foot; }
		c.SinceGround = c.IsGrounded ? 0.0f : c.SinceGround + dt;
		place(position);
	}

	void CharacterSystem3D::OnUpdate(Timestep ts, SceneMode mode) {
		if (!IsActiveInMode(mode) || !m_Running || !World()) return;
		const float dt = static_cast<float>(ts);
		auto& registry = *m_Context->Registry;
		// Kinematic bodies that scripts moved this frame get there in the physics step; for the characters, they are already
		// there (and back where they were afterwards: their velocity comes from that movement)
		struct Moved { btRigidBody* Body; btTransform Before; };
		std::vector<Moved> moved;
		if (dt > 0.0f && registry.view<CharacterController3DComponent>().size() > 0)
			for (auto k : registry.view<TransformComponent, Rigidbody3DComponent>()) {
				auto& rb = registry.get<Rigidbody3DComponent>(k);
				if (rb.Type != Rigidbody3DComponent::BodyType::Kinematic || !rb.RuntimeBody) continue;
				auto* component = static_cast<RigidBodyComponent*>(rb.RuntimeBody);
				btRigidBody* body = component->GetRigidBody();
				moved.push_back({ body, body->getWorldTransform() });
				body->setWorldTransform(PoseOf(m_Context->OwningScene->GetWorldPose({ k, m_Context->OwningScene })) * component->GetOffset());
				World()->updateSingleAabb(body);
			}
		WaterSystem* const water = registry.view<WaterComponent>().size() > 0 ? m_Context->OwningScene->GetSystem<WaterSystem>() : nullptr;
		LooseGroundSystem* const loose = registry.view<LooseGroundComponent>().size() > 0 ? m_Context->OwningScene->GetSystem<LooseGroundSystem>() : nullptr;
		for (auto e : registry.view<TransformComponent, CharacterController3DComponent>()) {
			auto& c = registry.get<CharacterController3DComponent>(e);
			if (!c.RuntimeController) Create(e);
			Entity entity{ e, m_Context->OwningScene };
			glm::vec3 at = m_Context->OwningScene->GetWorldPose(entity).Translation;   // the capsule lives in the world
			// Another player's character: where the network puts it
			if (c.NetworkDriven) {
				c.Velocity = c.GroundVelocity = glm::vec3(0.0f);
				c.MoveInput = glm::vec3(0.0f);
				c.JumpRequest = 0.0f;
				c.LastSynced = at;
				continue;
			}
			// Moved by a script (a teleport): nothing is pushed on the way
			if (glm::length(at - c.LastSynced) > 1e-4f) {
				c.Velocity = c.GroundVelocity = glm::vec3(0.0f);
				c.IsGrounded = false;
				c.GroundObject = nullptr;
			}
			// Standing on something that moved: along with it
			if (dt > 0.0f) {
				c.GroundVelocity = glm::vec3(0.0f);
				if (c.IsGrounded && c.GroundObject && InWorld(static_cast<const btCollisionObject*>(c.GroundObject))) {
					const glm::vec3 now = Glm(static_cast<const btCollisionObject*>(c.GroundObject)->getWorldTransform() * Bt(c.GroundLocal));
					const glm::vec3 d = now - c.GroundPoint;
					if (glm::dot(d, d) < 4.0f) { at += d; c.StandHeight += d.y; c.GroundVelocity = d / dt; }
				}
			}
			if (dt > 0.0f) {
				// The water it is in
				const float height = std::max(c.Height, 2.0f * c.Radius), was = c.InWater;
				const glm::vec3 feet = at - glm::vec3(0.0f, height * 0.5f, 0.0f);
				WaterSystem::Place place;
				bool in = water && water->Find(feet, place) && place.Under > 0.0f;
				// (its feet can be in the ground of the shore, or deeper than the water is)
				if (water && !in) in = water->Find(at, place) && place.Under > -height * 0.5f && (place.Under += height * 0.5f) > 0.0f;
				c.InWater = in ? std::clamp(place.Under / height, 0.0f, 1.0f) : 0.0f;
				c.WaterVelocity = in ? place.Velocity : glm::vec3(0.0f);
				if (!in) c.Swimming = false;
				if (in && was <= 0.0f && c.Velocity.y < -1.5f) water->Splash(place.Surface, c.Radius * 2.0f, std::min(-c.Velocity.y * 0.03f, 0.3f), std::min(-c.Velocity.y * 0.15f, 1.0f));
				// Snow and sand hold its legs back, the deeper it is in them
				if (LooseGroundSystem::Place on; loose && c.IsGrounded && loose->Find(feet, on)) {
					const float deep = std::clamp((on.Surface.y - feet.y) / (0.3f * height), 0.0f, 1.0f);
					c.MoveInput *= 1.0f - std::clamp(on.Of.GetComponent<LooseGroundComponent>().Slows, 0.0f, 1.0f) * deep;
				}
				// The same movement at any frame rate
				float left = std::min(dt, 0.1f);
				glm::vec3 p = at;
				while (left > 1e-6f) {
					const float step = std::min(left, 1.0f / 60.0f);
					Step(c, p, step);
					left -= step;
				}
				at = p;
				m_Context->OwningScene->SetWorldPosition(entity, at);
				if (c.IsGrounded && c.GroundObject) {
					c.GroundPoint = p;
					c.GroundLocal = Glm(static_cast<const btCollisionObject*>(c.GroundObject)->getWorldTransform().inverse() * Bt(p));
				}
				c.JumpRequest = 0.0f;
				c.SwimInput = 0.0f;
				c.MoveInput = glm::vec3(0.0f);   // asked for again every frame
			}
			c.LastSynced = at;
		}
		for (const Moved& k : moved) {
			k.Body->setWorldTransform(k.Before);
			World()->updateSingleAabb(k.Body);
		}
	}

}
