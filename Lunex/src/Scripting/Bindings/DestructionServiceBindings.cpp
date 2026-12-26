#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Physics/PhysicsExplosion.h"
#include "Scene/Systems/DestructionSystem.h"

// "Lunex.Destruction": DestructibleComponent, and explosions

namespace Lunex::ScriptBindings {

	namespace {
		DestructibleComponent* DestructibleOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<DestructibleComponent>() ? &e.GetComponent<DestructibleComponent>() : nullptr;
		}
		DestructionSystem* System() { return CurrentScene() ? CurrentScene()->GetSystem<DestructionSystem>() : nullptr; }
		glm::vec3 V3(const float* v) { return { v[0], v[1], v[2] }; }
	}

	void BindDestructionService() {
		static DestructionService t{};
		t.Size = sizeof(DestructionService);
		t.Has = [](void* e) { return DestructibleOf(e) != nullptr; };
		t.IsBroken = [](void* e) { auto* d = DestructibleOf(e); return d && DestructionSystem::StatusOf(*d).Broken; };
		t.Holding = [](void* e) {
			auto* d = DestructibleOf(e);
			if (!d) return 0.0f;
			const auto status = DestructionSystem::StatusOf(*d);
			return status.Pieces ? static_cast<float>(status.Holding) / static_cast<float>(status.Pieces) : 1.0f;
		};
		t.Hit = [](void* e, const float* point, const float* impulse) {
			if (!point || !impulse || !ComponentFor<DestructibleComponent>(e, "destructible.Hit", "has no Destructible component")) return false;
			return System() && System()->Hit(EntityOf(e), V3(point), V3(impulse));
		};
		t.Shatter = [](void* e) {
			if (!ComponentFor<DestructibleComponent>(e, "destructible.Shatter", "has no Destructible component")) return false;
			return System() && System()->Shatter(EntityOf(e));
		};
		t.Explode = [](const float* center, float radius, float force, float upwards) {
			return center && CurrentScene() ? PhysicsExplosion::Push(*CurrentScene(), V3(center), radius, force, upwards) : 0;
		};
		RegisterService("Lunex.Destruction", &t);
	}

}
