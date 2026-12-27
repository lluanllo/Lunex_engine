#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Components/PostProcessZoneComponent.h"

// "Lunex.PostZones": PostProcessZoneComponent

namespace Lunex::ScriptBindings {

	namespace {
		PostProcessZoneComponent* ZoneOf(void* handle, const char* function = nullptr) {
			Entity e = EntityOf(handle);
			if (e && e.HasComponent<PostProcessZoneComponent>()) return &e.GetComponent<PostProcessZoneComponent>();
			if (function) Warn(function, handle, "has no Post Process Zone component");
			return nullptr;
		}
	}

	void BindPostZoneService() {
		static PostZoneService t{};
		t.Size = sizeof(PostZoneService);
		t.Has = [](void* e) { return ZoneOf(e) != nullptr; };
		t.SetEnabled = [](void* e, bool on) { if (auto* z = ZoneOf(e, "postZone.SetEnabled")) z->Enabled = on; };
		t.IsEnabled = [](void* e) { const auto* z = ZoneOf(e); return z && z->Enabled; };
		t.SetWeight = [](void* e, float weight) { if (auto* z = ZoneOf(e, "postZone.SetWeight")) z->Weight = glm::clamp(weight, 0.0f, 1.0f); };
		t.GetWeight = [](void* e) { const auto* z = ZoneOf(e); return z ? z->Weight : 0.0f; };
		t.SetValue = [](void* e, const char* setting, const float* value) {
			auto* z = ZoneOf(e, "postZone.Set");
			if (!z || !setting || !value) return false;
			const bool done = z->Set(setting, { value[0], value[1], value[2] });
			if (!done) Warn("postZone.Set", e, "there is no image setting of that name");
			return done;
		};
		t.Clear = [](void* e, const char* setting) {
			auto* z = ZoneOf(e, "postZone.Clear");
			return z && setting && std::erase_if(z->Values, [&](const PostProcessOverride& v) { return v.Name == setting; }) > 0;
		};
		RegisterService("Lunex.PostZones", &t);
	}

}
