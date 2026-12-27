#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/CableSystem.h"

#include <algorithm>

// "Lunex.Cables": CableComponent

namespace Lunex::ScriptBindings {

	namespace {
		CableComponent* CableOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<CableComponent>() ? &e.GetComponent<CableComponent>() : nullptr;
		}
	}

	void BindCableService() {
		static CableService t{};
		t.Size = sizeof(CableService);
		t.Has = [](void* e) { return CableOf(e) != nullptr; };
		t.Tie = [](void* e, bool end, void* to, const float* point) {
			auto* c = ComponentFor<CableComponent>(e, "cable.Tie", "has no Cable component");
			if (!c) return;
			Entity target = EntityOf(to);
			(end ? c->To : c->From) = target ? static_cast<uint64_t>(target.GetUUID()) : 0;
			if (point) (end ? c->ToAnchor : c->FromAnchor) = { point[0], point[1], point[2] };
			if (end) c->Loose = false;
		};
		t.SetLoose = [](void* e, bool loose) { if (auto* c = ComponentFor<CableComponent>(e, "cable.LetGo", "has no Cable component")) c->Loose = loose; };
		t.Cut = [](void* e, float at) { if (auto* c = ComponentFor<CableComponent>(e, "cable.Cut", "has no Cable component")) c->CutRequested = std::clamp(at, 0.0f, 1.0f); };
		t.IsCut = [](void* e) { const auto* c = CableOf(e); return c && c->Runtime && c->Runtime->Cut; };
		t.Point = [](void* e, float at, float* point) {
			if (!CableOf(e) || !point) return false;
			const auto line = CableSystem::LineOf(*CurrentScene(), EntityOf(e));
			if (line.empty()) return false;
			const float place = std::clamp(at, 0.0f, 1.0f) * static_cast<float>(line.size() - 1);
			const size_t i = std::min(static_cast<size_t>(place), line.size() - 1), j = std::min(i + 1, line.size() - 1);
			const glm::vec3 p = glm::mix(line[i], line[j], place - static_cast<float>(i));
			for (int k = 0; k < 3; k++) point[k] = p[k];
			return true;
		};
		t.SetLength = [](void* e, float metres) { if (auto* c = ComponentFor<CableComponent>(e, "cable.SetLength", "has no Cable component")) CableSystem::SetLength(*c, metres); };
		t.GetLength = [](void* e) { return CableOf(e) ? CableSystem::LengthOf(*CurrentScene(), EntityOf(e)) : 0.0f; };
		t.Push = [](void* e, const float* point, const float* speed, float radius) {
			auto* c = ComponentFor<CableComponent>(e, "cable.Push", "has no Cable component");
			if (c && point && speed) CableSystem::Push(*c, { point[0], point[1], point[2] }, { speed[0], speed[1], speed[2] }, std::max(radius, 0.01f));
		};
		RegisterService("Lunex.Cables", &t);
	}

}
