#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/RouteSystem.h"

#include <algorithm>

// "Lunex.Route": Route components and curves

namespace Lunex::ScriptBindings {

	namespace {
		constexpr const char* kNoRoute = "has no Route component";
		RouteComponent* RouteFor(void* entity, const char* function) { return ComponentFor<RouteComponent>(entity, function, kNoRoute); }
		const RouteComponent* Peek(void* e) {
			Entity entity = EntityOf(e);
			return entity && entity.HasComponent<RouteComponent>() ? &entity.GetComponent<RouteComponent>() : nullptr;
		}
		// The curve of the route of the entity, or its own
		Math::Spline CurveFor(void* e) {
			Scene* scene = CurrentScene();
			Entity entity = EntityOf(e);
			if (!scene || !entity) return {};
			return RouteSystem::CurveOf(*scene, entity.HasComponent<RouteComponent>() ? RouteSystem::CurveEntity(*scene, entity) : entity);
		}
		// Before its first frame the wanted point is at Start
		float Progress(const RouteComponent& c, float length) {
			return !c.Run.Started ? std::clamp(c.Start, 0.0f, 1.0f) : length > 0.0f ? std::clamp(c.Run.Distance / length, 0.0f, 1.0f) : 0.0f;
		}
	}

	void BindRouteService() {
		static RouteService t{};
		t.Size = sizeof(RouteService);
		t.Has = [](void* e) { return Peek(e) != nullptr; };
		t.Pause = [](void* e) { if (auto* c = RouteFor(e, "route.Pause")) Route::Pause(c->Run); };
		t.Resume = [](void* e) { if (auto* c = RouteFor(e, "route.Resume")) Route::Resume(c->Run); };
		t.GetState = [](void* e) { const auto* c = Peek(e); return c ? static_cast<int>(c->Run.Now) : -1; };
		t.SetSpeed = [](void* e, float speed) { if (auto* c = RouteFor(e, "route.SetSpeed")) c->Run.SpeedOverride = std::max(speed, 0.0f); };
		t.GetSpeed = [](void* e) { const auto* c = Peek(e); return c ? Route::SpeedOf(c->Run, c->Speed) : 0.0f; };
		t.GetDistance = [](void* e) { const auto* c = Peek(e); if (!c) return 0.0f; const float length = CurveFor(e).Length(); return Progress(*c, length) * length; };
		t.GetProgress = [](void* e) { const auto* c = Peek(e); return c ? Progress(*c, CurveFor(e).Length()) : 0.0f; };
		t.PositionAt = [](void* e, float at, float* out) {
			const Math::Spline curve = CurveFor(e);
			if (curve.Empty() || !out) { Warn("route.PositionAt", e, "has no curve"); return false; }
			const glm::vec3 p = curve.PositionAt(std::clamp(at, 0.0f, 1.0f) * curve.Length());
			out[0] = p.x; out[1] = p.y; out[2] = p.z;
			return true;
		};
		RegisterService("Lunex.Route", &t);
	}

}
