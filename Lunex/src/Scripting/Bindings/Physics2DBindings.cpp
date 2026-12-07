#include "stpch.h"
#include "ScriptBindings.h"
#include "Physics/Physics.h"
#include <box2d/box2d.h>

// Rigidbody2D (Box2D)

namespace Lunex::ScriptBindings {

	void BindPhysics2D(EngineContext& context) {
		// === RIGIDBODY2D COMPONENT ===
		context.HasRigidbody2D = [](void* entity) -> bool {
			Entity ent = EntityOf(entity);
			if (!ent) return false;
			return ent.HasComponent<Rigidbody2DComponent>();
		};

		context.GetLinearVelocity = [](void* entity, Vec2* outVelocity) {
			Entity ent = EntityOf(entity);
			if (!ent || !outVelocity) return;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					b2Vec2 velocity = b2Body_GetLinearVelocity(bodyId);
					outVelocity->x = velocity.x;
					outVelocity->y = velocity.y;
				}
			}
		};

		context.SetLinearVelocity = [](void* entity, const Vec2* velocity) {
			Entity ent = EntityOf(entity);
			if (!ent || !velocity) return;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					b2Vec2 vel = { velocity->x, velocity->y };
					b2Body_SetLinearVelocity(bodyId, vel);
				}
			}
		};

		context.ApplyLinearImpulse = [](void* entity, const Vec2* impulse, bool wake) {
			Entity ent = EntityOf(entity);
			if (!ent || !impulse) return;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					b2Vec2 imp = { impulse->x, impulse->y };
					b2Vec2 point = b2Body_GetPosition(bodyId);
					b2Body_ApplyLinearImpulse(bodyId, imp, point, wake);
				}
			}
		};

		context.ApplyLinearImpulseToCenter = [](void* entity, const Vec2* impulse, bool wake) {
			Entity ent = EntityOf(entity);
			if (!ent || !impulse) return;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					b2Vec2 imp = { impulse->x, impulse->y };
					b2Vec2 point = b2Body_GetPosition(bodyId);
					b2Body_ApplyLinearImpulse(bodyId, imp, point, wake);
				}
			}
		};

		context.ApplyForce = [](void* entity, const Vec2* force, const Vec2* point, bool wake) {
			Entity ent = EntityOf(entity);
			if (!ent || !force || !point) return;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					b2Vec2 f = { force->x, force->y };
					b2Vec2 p = { point->x, point->y };
					b2Body_ApplyForce(bodyId, f, p, wake);
				}
			}
		};

		context.ApplyForceToCenter = [](void* entity, const Vec2* force, bool wake) {
			Entity ent = EntityOf(entity);
			if (!ent || !force) return;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					b2Vec2 f = { force->x, force->y };
					b2Vec2 point = b2Body_GetPosition(bodyId);
					b2Body_ApplyForce(bodyId, f, point, wake);
				}
			}
		};

		context.GetMass = [](void* entity) -> float {
			Entity ent = EntityOf(entity);
			if (!ent) return 0.0f;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					return b2Body_GetMass(bodyId);
				}
			}
			return 0.0f;
		};

		context.GetGravityScale = [](void* entity) -> float {
			Entity ent = EntityOf(entity);
			if (!ent) return 1.0f;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					return b2Body_GetGravityScale(bodyId);
				}
			}
			return 1.0f;
		};

		context.SetGravityScale = [](void* entity, float scale) {
			Entity ent = EntityOf(entity);
			if (!ent) return;
			
			if (ent.HasComponent<Rigidbody2DComponent>()) {
				auto& rb2d = ent.GetComponent<Rigidbody2DComponent>();
				if (rb2d.RuntimeBody) {
					b2BodyId bodyId = *static_cast<b2BodyId*>(rb2d.RuntimeBody);
					b2Body_SetGravityScale(bodyId, scale);
				}
			}
		};

	}

}
