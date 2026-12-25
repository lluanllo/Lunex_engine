#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

// Per-entity material overrides (the asset is untouched)

namespace Lunex::ScriptBindings {

	void BindMaterials(EngineContext& context) {
		// ---------------- Materials ----------------
		// Every override goes to the entity's own MaterialInstance (cloned first if shared)
		static auto materialOf = [](void* entity) -> MaterialInstance* {
			Entity ent = EntityOf(entity);
			if (!ent) return nullptr;
			if (!ent.HasComponent<MaterialComponent>()) return nullptr;
			auto& mc = ent.GetComponent<MaterialComponent>();
			if (!mc.Instance) return nullptr;
			if (mc.Instance.use_count() > 1) mc.Instance = mc.Instance->Clone();
			return mc.Instance.get();
		};

		static auto materialFor = [](void* entity, const char* function) -> MaterialInstance* {
			MaterialInstance* m = materialOf(entity);
			if (!m) Warn(function, entity, "has no material (a Material component)");
			return m;
		};

		context.SetMaterialColor = [](void* entity, const float* rgba) {
			if (auto* m = materialFor(entity, "material.SetColor"); m && rgba) m->SetAlbedo(glm::vec4(rgba[0], rgba[1], rgba[2], rgba[3]), true);
		};
		context.GetMaterialColor = [](void* entity, float* out) {
			if (auto* m = materialOf(entity); m && out) {
				const glm::vec4 c = m->GetAlbedo();
				out[0] = c.r; out[1] = c.g; out[2] = c.b; out[3] = c.a;
			}
		};
		context.SetMaterialFloat = [](void* entity, const char* property, float value) {
			auto* m = materialFor(entity, "material.SetFloat");
			if (!m || !property) return;
			const std::string p = property;
			if (p == "Metallic") m->SetMetallic(value, true);
			else if (p == "Roughness") m->SetRoughness(value, true);
			else if (p == "Specular") m->SetSpecular(value, true);
			else if (p == "EmissionIntensity") m->SetEmissionIntensity(value, true);
			else if (p == "NormalIntensity") m->SetNormalIntensity(value, true);
			else m->SetGraphParameter(p, glm::vec4(value));   // unknown name: node-graph parameter
		};
		context.GetMaterialFloat = [](void* entity, const char* property) -> float {
			auto* m = materialOf(entity);
			if (!m || !property) return 0.0f;
			const std::string p = property;
			if (p == "Metallic") return m->GetMetallic();
			if (p == "Roughness") return m->GetRoughness();
			if (p == "Specular") return m->GetSpecular();
			if (p == "EmissionIntensity") return m->GetEmissionIntensity();
			if (p == "NormalIntensity") return m->GetNormalIntensity();
			glm::vec4 v;
			return m->GetGraphParameter(p, v) ? v.x : 0.0f;
		};
		context.SetMaterialEmission = [](void* entity, const float* rgb, float intensity) {
			if (auto* m = materialFor(entity, "material.SetEmission"); m && rgb) {
				m->SetEmissionColor(glm::vec3(rgb[0], rgb[1], rgb[2]), true);
				m->SetEmissionIntensity(intensity, true);
			}
		};
		context.SetMaterialParameter = [](void* entity, const char* name, const float* rgba) {
			if (auto* m = materialFor(entity, "material.SetParameter"); m && name && rgba) m->SetGraphParameter(name, glm::vec4(rgba[0], rgba[1], rgba[2], rgba[3]));
		};
		context.ResetMaterial = [](void* entity) {
			if (auto* m = materialFor(entity, "material.Reset")) m->ResetOverrides();
		};

	}

}
