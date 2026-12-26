#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/ForceFieldSystem.h"

// "Lunex.Forces": ForceFieldComponent, and what the fields of the scene do at a point

namespace Lunex::ScriptBindings {

	namespace {
		ForceFieldComponent* FieldOf(void* handle, const char* function = nullptr) {
			Entity e = EntityOf(handle);
			if (e && e.HasComponent<ForceFieldComponent>()) return &e.GetComponent<ForceFieldComponent>();
			if (function) Warn(function, handle, "has no Force Field component");
			return nullptr;
		}
		float* ValueOf(ForceFieldComponent& f, int which) {
			switch (which) {
				case ForceService::Strength: return &f.Strength;
				case ForceService::Falloff: return &f.Falloff;
				case ForceService::Gusts: return &f.Gusts;
				case ForceService::DetailSize: return &f.DetailSize;
				case ForceService::Pull: return &f.Pull;
				case ForceService::Lift: return &f.Lift;
				case ForceService::Grip: return &f.Grip;
				default: return nullptr;
			}
		}
	}

	void BindForceService() {
		static ForceService t{};
		t.Size = sizeof(ForceService);
		t.Has = [](void* e) { return FieldOf(e) != nullptr; };
		t.SetEnabled = [](void* e, bool on) { if (auto* f = FieldOf(e, "forces.SetEnabled")) f->Enabled = on; };
		t.IsEnabled = [](void* e) { const auto* f = FieldOf(e); return f && f->Enabled; };
		t.SetValue = [](void* e, int which, float value) { if (auto* f = FieldOf(e, "forces.Set...")) if (float* v = ValueOf(*f, which)) *v = value; };
		t.GetValue = [](void* e, int which) { auto* f = FieldOf(e); const float* v = f ? ValueOf(*f, which) : nullptr; return v ? *v : 0.0f; };
		t.At = [](const float* point, float* air, float* push) {
			Scene* scene = CurrentScene();
			if (!scene || !point) return false;
			const FieldEffect at = ForceFieldSystem::At(*scene, { point[0], point[1], point[2] });
			for (int i = 0; i < 3; i++) { if (air) air[i] = at.Air[i]; if (push) push[i] = at.Push[i]; }
			return at.Any();
		};
		RegisterService("Lunex.Forces", &t);
	}

}
