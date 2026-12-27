#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/DecalSystem.h"

// "Lunex.Decals": the marks that the game leaves, and DecalComponent

namespace Lunex::ScriptBindings {

	namespace {
		DecalSystem* System() { Scene* scene = CurrentScene(); return scene ? scene->GetSystem<DecalSystem>() : nullptr; }
		DecalComponent* DecalOf(void* handle, const char* function = nullptr) {
			Entity e = EntityOf(handle);
			if (e && e.HasComponent<DecalComponent>()) return &e.GetComponent<DecalComponent>();
			if (function) Warn(function, handle, "has no Decal component");
			return nullptr;
		}
	}

	void BindDecalService() {
		static DecalService t{};
		t.Size = sizeof(DecalService);
		t.Spawn = [](const DecalService::Mark* m) -> uint32_t {
			DecalSystem* system = System();
			if (!system || !m || !m->Material) return 0;
			DecalSystem::Request request;
			request.Material = m->Material;
			request.Point = { m->Point[0], m->Point[1], m->Point[2] };
			request.Normal = { m->Normal[0], m->Normal[1], m->Normal[2] };
			request.Size = { m->Size[0], m->Size[1], m->Size[2] };
			request.Tint = { m->Tint[0], m->Tint[1], m->Tint[2], m->Tint[3] };
			request.Turn = m->Turn;
			request.Life = m->Life;
			request.FadeOut = m->FadeOut;
			request.Order = m->Order;
			if (Entity on = EntityOf(m->On)) request.On = on;
			return system->Spawn(request);
		};
		t.Remove = [](uint32_t id) { if (DecalSystem* system = System()) system->Remove(id); };
		t.Clear = [] { if (DecalSystem* system = System()) system->Clear(); };
		t.Prepare = [](const char* material) { DecalSystem* system = System(); return system && material && system->Prepare(material); };
		t.Has = [](void* e) { return DecalOf(e) != nullptr; };
		t.SetMaterial = [](void* e, const char* material) { if (auto* d = DecalOf(e, "decals.SetMaterial")) d->Material = material ? material : ""; };
		t.SetTint = [](void* e, const float* rgba) { if (auto* d = DecalOf(e, "decals.SetTint")) if (rgba) d->Tint = { rgba[0], rgba[1], rgba[2], rgba[3] }; };
		t.GetTint = [](void* e, float* rgba) { if (auto* d = DecalOf(e)) for (int i = 0; i < 4 && rgba; i++) rgba[i] = d->Tint[i]; };
		RegisterService("Lunex.Decals", &t);
	}

}
