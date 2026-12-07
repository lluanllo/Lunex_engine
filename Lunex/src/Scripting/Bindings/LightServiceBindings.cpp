#include "stpch.h"
#include "ScriptBindings.h"
#include "Scene/Lighting/Light.h"

// "Lunex.Lights": LightComponent

namespace Lunex::ScriptBindings {

	namespace {
		Light* LightOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<LightComponent>() ? e.GetComponent<LightComponent>().LightInstance.get() : nullptr;
		}
	}

	void BindLightService() {
		static LightService t{};
		t.Size = sizeof(LightService);
		t.Has = [](void* e) { return LightOf(e) != nullptr; };
		t.GetType = [](void* e) { Light* l = LightOf(e); return l ? static_cast<int>(l->GetType()) : -1; };
		t.GetColor = [](void* e, float* rgb) { if (Light* l = LightOf(e)) for (int i = 0; i < 3; i++) rgb[i] = l->GetColor()[i]; };
		t.SetColor = [](void* e, const float* rgb) { if (Light* l = LightOf(e); l && rgb) l->SetColor(glm::vec3(rgb[0], rgb[1], rgb[2])); };
		t.GetIntensity = [](void* e) { Light* l = LightOf(e); return l ? l->GetIntensity() : 0.0f; };
		t.SetIntensity = [](void* e, float v) { if (Light* l = LightOf(e)) l->SetIntensity(v); };
		t.GetRange = [](void* e) { Light* l = LightOf(e); return l ? l->GetRange() : 0.0f; };
		t.SetRange = [](void* e, float v) { if (Light* l = LightOf(e)) l->SetRange(v); };
		t.GetCone = [](void* e, float* innerOuter) {
			Light* l = LightOf(e);
			innerOuter[0] = l ? l->GetInnerConeAngle() : 0.0f;
			innerOuter[1] = l ? l->GetOuterConeAngle() : 0.0f;
		};
		t.SetCone = [](void* e, float inner, float outer) {
			if (Light* l = LightOf(e)) { l->SetOuterConeAngle(outer); l->SetInnerConeAngle(std::min(inner, outer)); }
		};
		t.GetCastShadows = [](void* e) { Light* l = LightOf(e); return l && l->GetCastShadows(); };
		t.SetCastShadows = [](void* e, bool cast) { if (Light* l = LightOf(e)) l->SetCastShadows(cast); };
		RegisterService("Lunex.Lights", &t);
	}

}
