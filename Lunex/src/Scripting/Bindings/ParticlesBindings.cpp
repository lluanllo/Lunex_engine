#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

// Particle systems

namespace Lunex::ScriptBindings {

	void BindParticles(EngineContext& context) {
		// ---------------- Particles ----------------
		static constexpr const char* kNone = "has no Particle System component";
		context.EmitParticles = [](void* entity, int count) {
			if (auto* ps = ComponentFor<ParticleSystemComponent>(entity, "particles.Emit", kNone)) ps->Emit(count);
		};
		context.SetParticlesPlaying = [](void* entity, bool playing) {
			if (playing) { if (auto* ps = ComponentFor<ParticleSystemComponent>(entity, "particles.Play", kNone)) ps->Play(); }
			else if (auto* ps = ComponentToStop<ParticleSystemComponent>(entity, "particles.Stop", kNone)) ps->Stop();
		};
		context.SetParticleRate = [](void* entity, float rate) {
			if (auto* ps = ComponentFor<ParticleSystemComponent>(entity, "particles.SetRate", kNone)) ps->Rate = std::max(0.0f, rate);
		};

	}

}
