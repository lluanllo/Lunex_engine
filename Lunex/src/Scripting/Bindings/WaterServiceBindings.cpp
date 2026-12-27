#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/WaterSystem.h"

// "Lunex.Water": WaterComponent, and the water of the scene at a point

namespace Lunex::ScriptBindings {

	namespace {
		WaterComponent* WaterOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<WaterComponent>() ? &e.GetComponent<WaterComponent>() : nullptr;
		}
		CharacterController3DComponent* CharacterOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<CharacterController3DComponent>() ? &e.GetComponent<CharacterController3DComponent>() : nullptr;
		}
		WaterSystem* System() { return CurrentScene() ? CurrentScene()->GetSystem<WaterSystem>() : nullptr; }
		glm::vec3 V3(const float* v) { return { v[0], v[1], v[2] }; }
		void Put(float* out, const glm::vec3& v) { out[0] = v.x; out[1] = v.y; out[2] = v.z; }

		float* ValueOf(WaterComponent& c, int which) {
			switch (which) {
				case WaterService::Speed: return &c.Speed;
				case WaterService::Waves: return &c.Waves;
				case WaterService::WaveLength: return &c.WaveLength;
				case WaterService::Wind: return &c.Wind;
				case WaterService::Depth: return &c.Depth;
				case WaterService::Clarity: return &c.Clarity;
				case WaterService::Turbulence: return &c.Turbulence;
				case WaterService::Radius: return &c.Radius;
				case WaterService::Density: return &c.Density;
				case WaterService::Drag: return &c.Drag;
				case WaterService::Sound: return &c.Sound;
				default: return nullptr;
			}
		}
	}

	void BindWaterService() {
		static WaterService t{};
		t.Size = sizeof(WaterService);
		t.Find = [](const float* point, WaterService::Place* place) {
			WaterSystem::Place p;
			if (!point || !place || !System() || !System()->Find(V3(point), p)) return false;
			place->Entity = HandleOf(static_cast<entt::entity>(p.Of));
			Put(place->Surface, p.Surface);
			Put(place->Normal, p.Normal);
			Put(place->Velocity, p.Velocity);
			place->Under = p.Under;
			place->Depth = p.Depth;
			return true;
		};
		t.Splash = [](const float* point, float radius, float height, float foam) { return point && System() && System()->Splash(V3(point), radius, height, foam); };
		t.Has = [](void* e) { return WaterOf(e) != nullptr; };
		t.SetValue = [](void* e, int which, float value) {
			auto* c = ComponentFor<WaterComponent>(e, "water", "has no Water component");
			if (c && which == WaterService::Flowing) c->Flowing = value > 0.5f;
			else if (float* v = c ? ValueOf(*c, which) : nullptr) *v = value;
		};
		t.GetValue = [](void* e, int which) {
			auto* c = WaterOf(e);
			if (c && which == WaterService::Flowing) return c->Flowing ? 1.0f : 0.0f;
			const float* v = c ? ValueOf(*c, which) : nullptr;
			return v ? *v : 0.0f;
		};
		t.SetColor = [](void* e, const float* rgb) {
			auto* c = ComponentFor<WaterComponent>(e, "water.SetColor", "has no Water component");
			if (c && rgb) c->Color = V3(rgb);
		};
		t.CharacterInWater = [](void* e, bool* swims) {
			const auto* c = CharacterOf(e);
			if (swims) *swims = c && c->Swimming;
			return c ? c->InWater : 0.0f;
		};
		t.CharacterSwim = [](void* e, float up) { if (auto* c = ComponentFor<CharacterController3DComponent>(e, "water.Swim", "has no Character Controller 3D")) c->SwimInput = up; };
		RegisterService("Lunex.Water", &t);
	}

}
