#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

// Particle systems

namespace Lunex::ScriptBindings {

	namespace {
		// The particles a geometry node graph makes on the entity (null = it has none)
		ParticleEffect* EffectOf(void* handle) {
			Entity entity = EntityOf(handle);
			if (!entity || entity.HasComponent<ParticleSystemComponent>() || !entity.HasComponent<GeometryNodesComponent>()) return nullptr;
			return &entity.GetComponent<GeometryNodesComponent>().State.Particles;
		}
	}

	void BindParticles(EngineContext& context) {
		// ---------------- Particles ----------------
		static constexpr const char* kNone = "has no Particle System component nor particles made with Geometry Nodes";
		context.EmitParticles = [](void* entity, int count) {
			if (auto* effect = EffectOf(entity)) { effect->Emit(count); return; }
			if (auto* ps = ComponentFor<ParticleSystemComponent>(entity, "particles.Emit", kNone)) ps->Emit(count);
		};
		context.SetParticlesPlaying = [](void* entity, bool playing) {
			if (auto* effect = EffectOf(entity)) { if (playing) effect->Play(); else effect->Stop(); return; }
			if (playing) { if (auto* ps = ComponentFor<ParticleSystemComponent>(entity, "particles.Play", kNone)) ps->Play(); }
			else if (auto* ps = ComponentToStop<ParticleSystemComponent>(entity, "particles.Stop", kNone)) ps->Stop();
		};
		context.SetParticleRate = [](void* entity, float rate) {
			if (auto* effect = EffectOf(entity)) { effect->SetRate(rate); return; }
			if (auto* ps = ComponentFor<ParticleSystemComponent>(entity, "particles.SetRate", kNone)) ps->SetRate(rate);
		};

	}

}
