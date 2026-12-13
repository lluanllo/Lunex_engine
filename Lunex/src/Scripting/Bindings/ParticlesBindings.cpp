#include "stpch.h"
#include "ScriptBindings.h"

// Particle systems

namespace Lunex::ScriptBindings {

	void BindParticles(EngineContext& context) {
		// ---------------- Particles ----------------
		static auto particlesOf = [](void* entity) -> ParticleSystemComponent* {
			Entity ent = EntityOf(entity);
			if (!ent) return nullptr;
			return ent.HasComponent<ParticleSystemComponent>() ? &ent.GetComponent<ParticleSystemComponent>() : nullptr;
		};
		context.EmitParticles = [](void* entity, int count) {
			if (auto* ps = particlesOf(entity)) ps->Emit(count);
		};
		context.SetParticlesPlaying = [](void* entity, bool playing) {
			if (auto* ps = particlesOf(entity)) { if (playing) ps->Play(); else ps->Stop(); }
		};
		context.SetParticleRate = [](void* entity, float rate) {
			if (auto* ps = particlesOf(entity)) ps->Rate = std::max(0.0f, rate);
		};

	}

}
