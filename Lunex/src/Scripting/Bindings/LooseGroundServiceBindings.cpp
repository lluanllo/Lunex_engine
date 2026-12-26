#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/LooseGroundSystem.h"

// "Lunex.LooseGround": snow, sand, ash and mud (LooseGroundComponent)

namespace Lunex::ScriptBindings {

	namespace {
		LooseGroundSystem* System() { Scene* scene = CurrentScene(); return scene ? scene->GetSystem<LooseGroundSystem>() : nullptr; }
	}

	void BindLooseGroundService() {
		static LooseGroundService t{};
		t.Size = sizeof(LooseGroundService);
		t.At = [](const float* point, float* surface, float* thick, float* firm) {
			LooseGroundSystem* system = System();
			LooseGroundSystem::Place place;
			if (!system || !point || !system->Find({ point[0], point[1], point[2] }, place)) return false;
			for (int i = 0; i < 3; i++) if (surface) surface[i] = place.Surface[i];
			if (thick) *thick = place.Thick;
			if (firm) *firm = place.Firm;
			return true;
		};
		t.Dig = [](const float* p, float radius, float depth) { LooseGroundSystem* system = System(); return system && p ? system->Dig({ p[0], p[1], p[2] }, radius, depth) : 0.0f; };
		t.Pour = [](const float* p, float radius, float volume) { LooseGroundSystem* system = System(); return system && p && system->Pour({ p[0], p[1], p[2] }, radius, volume); };
		t.SetFalls = [](void* handle, float centimetres) {
			Entity e = EntityOf(handle);
			if (e && e.HasComponent<LooseGroundComponent>()) e.GetComponent<LooseGroundComponent>().Falls = centimetres;
			else Warn("looseGround.SetFalls", handle, "has no Loose Ground component");
		};
		RegisterService("Lunex.LooseGround", &t);
	}

}
