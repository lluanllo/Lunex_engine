#include "stpch.h"
#include "ScriptBindings.h"
#include "Physics/Physics.h"

// Rigidbody3D (Bullet)

namespace Lunex::ScriptBindings {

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
			}
		};

		context.SetLinearVelocity3D = [](void* entity, const Vec3* velocity) {
			Entity ent = EntityOf(entity);
			if (!ent || !velocity) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->SetLinearVelocity(glm::vec3(*velocity));
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent || !velocity) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->SetAngularVelocity(glm::vec3(*velocity));
				}
			}
		};

		context.ApplyForce3D = [](void* entity, const Vec3* force) {
			Entity ent = EntityOf(entity);
			if (!ent || !force) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->ApplyForce(glm::vec3(*force));
				}
			}
		};

		context.ApplyForceAtPoint3D = [](void* entity, const Vec3* force, const Vec3* point) {
			Entity ent = EntityOf(entity);
			if (!ent || !force || !point) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->ApplyForce(glm::vec3(*force), glm::vec3(*point));
				}
			}
		};

		context.ApplyImpulse3D = [](void* entity, const Vec3* impulse) {
			Entity ent = EntityOf(entity);
			if (!ent || !impulse) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->ApplyImpulse(glm::vec3(*impulse));
				}
			}
		};

		context.ApplyImpulseAtPoint3D = [](void* entity, const Vec3* impulse, const Vec3* point) {
			Entity ent = EntityOf(entity);
			if (!ent || !impulse || !point) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->ApplyImpulse(glm::vec3(*impulse), glm::vec3(*point));
				}
			}
		};

		context.ApplyTorque3D = [](void* entity, const Vec3* torque) {
			Entity ent = EntityOf(entity);
			if (!ent || !torque) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->ApplyTorque(glm::vec3(*torque));
				}
			}
		};

		context.ApplyTorqueImpulse3D = [](void* entity, const Vec3* torque) {
			Entity ent = EntityOf(entity);
			if (!ent || !torque) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->ApplyTorqueImpulse(glm::vec3(*torque));
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				rb3d.Mass = mass;
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->SetMass(mass);
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				rb3d.Friction = friction;
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->SetFriction(friction);
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				rb3d.Restitution = restitution;
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->SetRestitution(restitution);
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				rb3d.LinearDamping = damping;
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					// SetDamping takes both linear and angular, so preserve angular
					body->SetDamping(damping, rb3d.AngularDamping);
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				rb3d.AngularDamping = damping;
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					// SetDamping takes both linear and angular, so preserve linear
					body->SetDamping(rb3d.LinearDamping, damping);
				}
			}
		};

		context.SetLinearFactor3D = [](void* entity, const Vec3* factor) {
			Entity ent = EntityOf(entity);
			if (!ent || !factor) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				rb3d.LinearFactor = glm::vec3(*factor);
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->SetLinearFactor(glm::vec3(*factor));
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent || !factor) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				rb3d.AngularFactor = glm::vec3(*factor);
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->SetAngularFactor(glm::vec3(*factor));
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					// Bullet clears forces by setting them to zero
					btRigidBody* btBody = body->GetRigidBody();
					if (btBody) {
						btBody->clearForces();
					}
				}
			}
		};

		context.Activate3D = [](void* entity) {
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->Activate();
				}
			}
		};

		context.Deactivate3D = [](void* entity) {
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					// SetActivationState with WANTS_DEACTIVATION
					body->SetActivationState(WANTS_DEACTIVATION);
				}
			}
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
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody3DComponent>()) {
				auto& rb3d = ent.GetComponent<Rigidbody3DComponent>();
				if (rb3d.RuntimeBody) {
					RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
					body->SetKinematic(kinematic);
				}
			}
		};

	}

}
