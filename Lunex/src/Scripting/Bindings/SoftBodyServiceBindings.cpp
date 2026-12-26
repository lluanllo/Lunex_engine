#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/SoftBodySystem.h"

// "Lunex.SoftBodies": SoftBodyComponent

namespace Lunex::ScriptBindings {

	namespace {
		SoftBodyComponent* SoftOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<SoftBodyComponent>() ? &e.GetComponent<SoftBodyComponent>() : nullptr;
		}
		glm::vec3 V3(const float* v) { return { v[0], v[1], v[2] }; }
	}

	void BindSoftBodyService() {
		static SoftBodyService t{};
		t.Size = sizeof(SoftBodyService);
		t.Has = [](void* e) { return SoftOf(e) != nullptr; };
		t.Push = [](void* e, const float* point, const float* impulse, float radius) {
			auto* c = ComponentFor<SoftBodyComponent>(e, "softBody.Push", "has no Soft Body component");
			return c && point && impulse && SoftBodySystem::Push(*c, V3(point), V3(impulse), radius);
		};
		t.SetVelocity = [](void* e, const float* velocity, const float* spin) {
			auto* c = ComponentFor<SoftBodyComponent>(e, "softBody.SetVelocity", "has no Soft Body component");
			return c && velocity && SoftBodySystem::SetVelocity(*c, V3(velocity), spin ? V3(spin) : glm::vec3(0.0f));
		};
		t.GetVelocity = [](void* e, float* velocity) {
			auto* c = SoftOf(e);
			glm::vec3 v(0.0f);
			const bool moves = c && SoftBodySystem::GetVelocity(*c, v);
			if (velocity) { velocity[0] = v.x; velocity[1] = v.y; velocity[2] = v.z; }
			return moves;
		};
		t.SetValue = [](void* e, int which, float value) {
			auto* c = ComponentFor<SoftBodyComponent>(e, "softBody", "has no Soft Body component");
			if (!c) return;
			switch (which) {
				case SoftBodyService::Stiffness: c->Stiffness = value; break;
				case SoftBodyService::Inflation: c->Inflation = value; break;
				case SoftBodyService::Damping: c->Damping = value; break;
				case SoftBodyService::Friction: c->Friction = value; break;
				case SoftBodyService::GravityScale: c->GravityScale = value; break;
				default: break;
			}
		};
		t.GetValue = [](void* e, int which) {
			auto* c = SoftOf(e);
			if (!c) return 0.0f;
			switch (which) {
				case SoftBodyService::Stiffness: return c->Stiffness;
				case SoftBodyService::Inflation: return c->Inflation;
				case SoftBodyService::Damping: return c->Damping;
				case SoftBodyService::Friction: return c->Friction;
				case SoftBodyService::GravityScale: return c->GravityScale;
				case SoftBodyService::Mass: return SoftBodySystem::StatusOf(*c).Mass;
				case SoftBodyService::Volume: return SoftBodySystem::StatusOf(*c).Volume;
				default: return 0.0f;
			}
		};
		t.Attach = [](void* e, int where, void* to, const char* bone) {
			auto* c = ComponentFor<SoftBodyComponent>(e, "softBody.Attach", "has no Soft Body component");
			if (!c) return;
			Entity target = EntityOf(to);
			c->Attached = static_cast<SoftBodyComponent::Hold>(std::clamp(where, 0, static_cast<int>(SoftBodyComponent::Hold::Around)));
			c->AttachTo = target ? static_cast<uint64_t>(target.GetUUID()) : 0;
			c->AttachBone = bone ? bone : "";
		};
		RegisterService("Lunex.SoftBodies", &t);
	}

}
