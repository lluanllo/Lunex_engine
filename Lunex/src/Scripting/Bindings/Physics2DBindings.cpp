#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Physics/Physics.h"
#include <box2d/box2d.h>

// Rigidbody2D (Box2D)

namespace Lunex::ScriptBindings {

	namespace {
		// The body a function is going to change; null after saying why there is none
		b2BodyId* BodyFor(void* entity, const char* function) {
			auto* rb2d = ComponentFor<Rigidbody2DComponent>(entity, function, "has no Rigidbody 2D component");
			if (!rb2d) return nullptr;
			if (!rb2d->RuntimeBody) Warn(function, entity, "has no 2D physics body yet");
			return static_cast<b2BodyId*>(rb2d->RuntimeBody);
		}
	}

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
			if (!velocity) return;
			b2BodyId* body = BodyFor(entity, "rigidbody.SetVelocity");
			if (!body) return;
			b2Body_SetLinearVelocity(*body, { velocity->x, velocity->y });
		};

		context.ApplyLinearImpulse = [](void* entity, const Vec2* impulse, bool wake) {
			if (!impulse) return;
			b2BodyId* body = BodyFor(entity, "rigidbody.ApplyImpulse");
			if (!body) return;
			b2Body_ApplyLinearImpulse(*body, { impulse->x, impulse->y }, b2Body_GetPosition(*body), wake);
		};

		context.ApplyLinearImpulseToCenter = [](void* entity, const Vec2* impulse, bool wake) {
			if (!impulse) return;
			b2BodyId* body = BodyFor(entity, "rigidbody.ApplyImpulse");
			if (!body) return;
			b2Body_ApplyLinearImpulse(*body, { impulse->x, impulse->y }, b2Body_GetPosition(*body), wake);
		};

		context.ApplyForce = [](void* entity, const Vec2* force, const Vec2* point, bool wake) {
			if (!force || !point) return;
			b2BodyId* body = BodyFor(entity, "rigidbody.ApplyForce");
			if (!body) return;
			b2Body_ApplyForce(*body, { force->x, force->y }, { point->x, point->y }, wake);
		};

		context.ApplyForceToCenter = [](void* entity, const Vec2* force, bool wake) {
			if (!force) return;
			b2BodyId* body = BodyFor(entity, "rigidbody.ApplyForce");
			if (!body) return;
			b2Body_ApplyForce(*body, { force->x, force->y }, b2Body_GetPosition(*body), wake);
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
			b2BodyId* body = BodyFor(entity, "rigidbody.SetGravityScale");
			if (!body) return;
			b2Body_SetGravityScale(*body, scale);
		};

	}

}
