#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/GasSystem.h"

// "Lunex.Fire": GasDomainComponent, GasSourceComponent and the particles that go with them

namespace Lunex::ScriptBindings {

	namespace {
		static constexpr const char* kNone = "has no Gas Domain nor Gas Source component, nor do its children";

		// (one that is asked to change and has none says it in the log)
		Entity FireFor(void* handle, const char* function) {
			Entity entity = EntityOf(handle);
			if (entity && GasSystem::HasFire(*CurrentScene(), entity)) return entity;
			Warn(function, handle, kNone);
			return {};
		}
		GasDomainComponent* DomainOf(void* handle) {
			Entity e = EntityOf(handle);
			Entity domain = e ? GasSystem::DomainOf(*CurrentScene(), e) : Entity{};
			return domain ? &domain.GetComponent<GasDomainComponent>() : nullptr;
		}
		GasSourceComponent* SourceOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<GasSourceComponent>() ? &e.GetComponent<GasSourceComponent>() : nullptr;
		}
		float* ValueOf(void* handle, int which) {
			if (which <= FireService::Speed) {
				GasDomainComponent* d = DomainOf(handle);
				if (!d) return nullptr;
				switch (which) {
					case FireService::Brightness: return &d->FireIntensity;
					case FireService::Light: return &d->LightIntensity;
					case FireService::SmokeDensity: return &d->SmokeDensity;
					case FireService::Speed: return &d->TimeScale;
					default: return nullptr;
				}
			}
			GasSourceComponent* s = SourceOf(handle);
			if (!s) return nullptr;
			switch (which) {
				case FireService::Fuel: return &s->Fuel;
				case FireService::Smoke: return &s->Smoke;
				case FireService::Flow: return &s->Flow;
				case FireService::Force: return &s->Force;
				case FireService::Sound: return &s->Sound;
				default: return nullptr;
			}
		}
		glm::vec3* VectorOf(void* handle, int which) {
			if (which == FireService::Velocity) { GasSourceComponent* s = SourceOf(handle); return s ? &s->Velocity : nullptr; }
			GasDomainComponent* d = DomainOf(handle);
			if (!d) return nullptr;
			return which == FireService::Wind ? &d->Wind : which == FireService::Tint ? &d->FireTint : which == FireService::SmokeColor ? &d->SmokeColor : nullptr;
		}
	}

	void BindFireService() {
		static FireService t{};
		t.Size = sizeof(FireService);
		t.Has = [](void* e) { Entity entity = EntityOf(e); return entity && GasSystem::HasFire(*CurrentScene(), entity); };
		t.Start = [](void* e) { if (Entity entity = FireFor(e, "fire.Start")) GasSystem::Start(*CurrentScene(), entity); };
		t.Stop = [](void* e) { if (Entity entity = FireFor(e, "fire.Stop")) GasSystem::Stop(*CurrentScene(), entity); };
		t.Clear = [](void* e) { if (Entity entity = FireFor(e, "fire.Clear")) GasSystem::Clear(*CurrentScene(), entity); };
		t.IsFeeding = [](void* e) { Entity entity = EntityOf(e); return entity && GasSystem::IsFeeding(*CurrentScene(), entity); };
		t.SetValue = [](void* e, int which, float value) { if (float* v = ValueOf(e, which)) *v = value; };
		t.GetValue = [](void* e, int which) { const float* v = ValueOf(e, which); return v ? *v : 0.0f; };
		t.SetVector = [](void* e, int which, const float* xyz) { glm::vec3* v = VectorOf(e, which); if (v && xyz) *v = { xyz[0], xyz[1], xyz[2] }; };
		t.GetVector = [](void* e, int which, float* xyz) {
			const glm::vec3* v = VectorOf(e, which);
			for (int i = 0; xyz && i < 3; i++) xyz[i] = v ? (*v)[i] : 0.0f;
		};
		RegisterService("Lunex.Fire", &t);
	}

}
