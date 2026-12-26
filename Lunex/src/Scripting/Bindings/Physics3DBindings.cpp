#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Physics/Physics.h"
#include "Scene/Systems/DestructionSystem.h"
#include "Scene/Systems/SoftBodySystem.h"

// Rigidbody3D (Bullet)

namespace Lunex::ScriptBindings {

	namespace {
		constexpr const char* kNoBody = "has no Rigidbody 3D component";
		// The body a function is going to change; null after saying why there is none
		RigidBodyComponent* BodyFor(void* entity, const char* function) {
			auto* rb3d = ComponentFor<Rigidbody3DComponent>(entity, function, kNoBody);
			if (!rb3d) return nullptr;
			if (!rb3d->RuntimeBody) Warn(function, entity, rb3d->Replaced ? "is in pieces: use destructible.Hit" : "has no 3D physics body yet");
			return static_cast<RigidBodyComponent*>(rb3d->RuntimeBody);
		}
	}

	namespace {
		bool DestructibleReplaced(void* entity) {
			Entity e = EntityOf(entity);
			return e && e.HasComponent<Rigidbody3DComponent>() && e.GetComponent<Rigidbody3DComponent>().Replaced;
		}

		// A dynamic body that the next step makes (just instantiated): what it is given now, it starts with
		Rigidbody3DComponent* NotMadeYet(void* entity) {
			Entity e = EntityOf(entity);
			if (!e || !e.HasComponent<Rigidbody3DComponent>()) return nullptr;
			auto& body = e.GetComponent<Rigidbody3DComponent>();
			return body.WaitsForBody() ? &body : nullptr;
		}
	}

	void BindPhysics3D(EngineContext& context) {
		// === RIGIDBODY3D COMPONENT (Bullet3) ===
		context.HasRigidbody3D = [](void* entity) -> bool {
			Entity ent = EntityOf(entity);
			if (!ent) return false;
			return ent.HasComponent<Rigidbody3DComponent>();
		};

		context.GetLinearVelocity3D = [](void* entity, Vec3* outVelocity) {
			Entity ent = EntityOf(entity);
			if (!ent || !outVelocity) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					glm::vec3 vel = body->GetLinearVelocity();
					*outVelocity = Vec3(vel);
				}
				else if (auto* waits = NotMadeYet(entity)) *outVelocity = Vec3(waits->StartVelocity);
			}
		};

		context.SetLinearVelocity3D = [](void* entity, const Vec3* velocity) {
			if (!velocity) return;
			if (auto* waits = NotMadeYet(entity)) { waits->StartVelocity = glm::vec3(*velocity); return; }
			if (auto* body = BodyFor(entity, "rigidbody3d.SetLinearVelocity")) body->SetLinearVelocity(glm::vec3(*velocity));
		};

		context.GetAngularVelocity3D = [](void* entity, Vec3* outVelocity) {
			Entity ent = EntityOf(entity);
			if (!ent || !outVelocity) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					glm::vec3 vel = body->GetAngularVelocity();
					*outVelocity = Vec3(vel);
				}
			}
		};

		context.SetAngularVelocity3D = [](void* entity, const Vec3* velocity) {
			if (!velocity) return;
			if (auto* waits = NotMadeYet(entity)) { waits->StartSpin = glm::vec3(*velocity); return; }
			if (auto* body = BodyFor(entity, "rigidbody3d.SetAngularVelocity")) body->SetAngularVelocity(glm::vec3(*velocity));
		};

		context.ApplyForce3D = [](void* entity, const Vec3* force) {
			if (!force) return;
			if (auto* body = BodyFor(entity, "rigidbody3d.ApplyForce")) body->ApplyForce(glm::vec3(*force));
		};

		context.ApplyForceAtPoint3D = [](void* entity, const Vec3* force, const Vec3* point) {
			if (!force || !point) return;
			if (auto* body = BodyFor(entity, "rigidbody3d.ApplyForceAtPoint")) body->ApplyForce(glm::vec3(*force), glm::vec3(*point));
		};

		context.ApplyImpulse3D = [](void* entity, const Vec3* impulse) {
			if (!impulse) return;
			if (auto* waits = NotMadeYet(entity)) { waits->StartVelocity += glm::vec3(*impulse) / std::max(waits->Mass, 1e-3f); return; }
			if (auto* body = BodyFor(entity, "rigidbody3d.ApplyImpulse")) body->ApplyImpulse(glm::vec3(*impulse));
		};

		context.ApplyImpulseAtPoint3D = [](void* entity, const Vec3* impulse, const Vec3* point) {
			if (!impulse || !point) return;
			// (what breaks takes it at that point, body or pieces)
			if (Entity e = EntityOf(entity); e && e.HasComponent<DestructibleComponent>())
				if (auto* destruction = e.GetScene()->GetSystem<DestructionSystem>()) destruction->Hit(e, glm::vec3(*point), glm::vec3(*impulse));
			if (Entity e = EntityOf(entity); e && e.HasComponent<SoftBodyComponent>()) { SoftBodySystem::Push(e.GetComponent<SoftBodyComponent>(), glm::vec3(*point), glm::vec3(*impulse), 0.1f); return; }
			if (DestructibleReplaced(entity)) return;
			if (auto* body = BodyFor(entity, "rigidbody3d.ApplyImpulseAtPoint")) body->ApplyImpulse(glm::vec3(*impulse), glm::vec3(*point));
		};

		context.ApplyTorque3D = [](void* entity, const Vec3* torque) {
			if (!torque) return;
			if (auto* body = BodyFor(entity, "rigidbody3d.ApplyTorque")) body->ApplyTorque(glm::vec3(*torque));
		};

		context.ApplyTorqueImpulse3D = [](void* entity, const Vec3* torque) {
			if (!torque) return;
			if (auto* body = BodyFor(entity, "rigidbody3d.ApplyTorqueImpulse")) body->ApplyTorqueImpulse(glm::vec3(*torque));
		};

		context.GetMass3D = [](void* entity) -> float {
			Entity ent = EntityOf(entity);
			if (!ent) return 0.0f;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					return body->GetMass();
				}
			}
			return 0.0f;
		};

		context.SetMass3D = [](void* entity, float mass) {
			auto* rb3d = ComponentFor<Rigidbody3DComponent>(entity, "rigidbody3d.SetMass", kNoBody);
			if (!rb3d) return;
			rb3d->Mass = mass;
			if (rb3d->RuntimeBody) static_cast<RigidBodyComponent*>(rb3d->RuntimeBody)->SetMass(mass);
		};

		context.GetFriction3D = [](void* entity) -> float {
			Entity ent = EntityOf(entity);
			if (!ent) return 0.5f;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				return rb3d.Friction;
			}
			return 0.5f;
		};

		context.SetFriction3D = [](void* entity, float friction) {
			auto* rb3d = ComponentFor<Rigidbody3DComponent>(entity, "rigidbody3d.SetFriction", kNoBody);
			if (!rb3d) return;
			rb3d->Friction = friction;
			if (rb3d->RuntimeBody) static_cast<RigidBodyComponent*>(rb3d->RuntimeBody)->SetFriction(friction);
		};

		context.GetRestitution3D = [](void* entity) -> float {
			Entity ent = EntityOf(entity);
			if (!ent) return 0.0f;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				return rb3d.Restitution;
			}
			return 0.0f;
		};

		context.SetRestitution3D = [](void* entity, float restitution) {
			auto* rb3d = ComponentFor<Rigidbody3DComponent>(entity, "rigidbody3d.SetRestitution", kNoBody);
			if (!rb3d) return;
			rb3d->Restitution = restitution;
			if (rb3d->RuntimeBody) static_cast<RigidBodyComponent*>(rb3d->RuntimeBody)->SetRestitution(restitution);
		};

		context.GetLinearDamping3D = [](void* entity) -> float {
			Entity ent = EntityOf(entity);
			if (!ent) return 0.0f;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				return rb3d.LinearDamping;
			}
			return 0.0f;
		};

		context.SetLinearDamping3D = [](void* entity, float damping) {
			auto* rb3d = ComponentFor<Rigidbody3DComponent>(entity, "rigidbody3d.SetLinearDamping", kNoBody);
			if (!rb3d) return;
			rb3d->LinearDamping = damping;
			if (rb3d->RuntimeBody) static_cast<RigidBodyComponent*>(rb3d->RuntimeBody)->SetDamping(damping, rb3d->AngularDamping);
		};

		context.GetAngularDamping3D = [](void* entity) -> float {
			Entity ent = EntityOf(entity);
			if (!ent) return 0.0f;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				return rb3d.AngularDamping;
			}
			return 0.0f;
		};

		context.SetAngularDamping3D = [](void* entity, float damping) {
			auto* rb3d = ComponentFor<Rigidbody3DComponent>(entity, "rigidbody3d.SetAngularDamping", kNoBody);
			if (!rb3d) return;
			rb3d->AngularDamping = damping;
			if (rb3d->RuntimeBody) static_cast<RigidBodyComponent*>(rb3d->RuntimeBody)->SetDamping(rb3d->LinearDamping, damping);
		};

		context.SetLinearFactor3D = [](void* entity, const Vec3* factor) {
			if (!factor) return;
			auto* rb3d = ComponentFor<Rigidbody3DComponent>(entity, "rigidbody3d.SetLinearFactor", kNoBody);
			if (!rb3d) return;
			rb3d->LinearFactor = glm::vec3(*factor);
			if (rb3d->RuntimeBody) static_cast<RigidBodyComponent*>(rb3d->RuntimeBody)->SetLinearFactor(glm::vec3(*factor));
		};

		context.GetLinearFactor3D = [](void* entity, Vec3* outFactor) {
			Entity ent = EntityOf(entity);
			if (!ent || !outFactor) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				*outFactor = Vec3(rb3d.LinearFactor);
			}
		};

		context.SetAngularFactor3D = [](void* entity, const Vec3* factor) {
			if (!factor) return;
			auto* rb3d = ComponentFor<Rigidbody3DComponent>(entity, "rigidbody3d.SetAngularFactor", kNoBody);
			if (!rb3d) return;
			rb3d->AngularFactor = glm::vec3(*factor);
			if (rb3d->RuntimeBody) static_cast<RigidBodyComponent*>(rb3d->RuntimeBody)->SetAngularFactor(glm::vec3(*factor));
		};

		context.GetAngularFactor3D = [](void* entity, Vec3* outFactor) {
			Entity ent = EntityOf(entity);
			if (!ent || !outFactor) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				*outFactor = Vec3(rb3d.AngularFactor);
			}
		};

		context.ClearForces3D = [](void* entity) {
			if (auto* body = BodyFor(entity, "rigidbody3d.ClearForces")) {
				// Bullet clears forces by setting them to zero
				if (btRigidBody* btBody = body->GetRigidBody()) btBody->clearForces();
			}
		};

		context.Activate3D = [](void* entity) {
			if (auto* body = BodyFor(entity, "rigidbody3d.Activate")) body->Activate();
		};

		context.Deactivate3D = [](void* entity) {
			// SetActivationState with WANTS_DEACTIVATION
			if (auto* body = BodyFor(entity, "rigidbody3d.Deactivate")) body->SetActivationState(WANTS_DEACTIVATION);
		};

		context.IsActive3D = [](void* entity) -> bool {
			Entity ent = EntityOf(entity);
			if (!ent) return false;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					return body->IsActive();
				}
			}
			return false;
		};

		context.IsKinematic3D = [](void* entity) -> bool {
			Entity ent = EntityOf(entity);
			if (!ent) return false;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					return body->IsKinematic();
				}
			}
			return false;
		};

		context.SetKinematic3D = [](void* entity, bool kinematic) {
			if (auto* body = BodyFor(entity, "rigidbody3d.SetKinematic")) body->SetKinematic(kinematic);
		};

	}

}
