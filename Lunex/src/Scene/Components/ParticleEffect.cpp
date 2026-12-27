#include "stpch.h"
#include "ParticleEffect.h"

#include "Geometry/Data/ParticleEmitter.h"
#include "Renderer/Particles/ParticleProgram.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>

namespace Lunex {

	namespace {
		using PSC = ParticleSystemComponent;

		// The settings and the program of an emitter
		void Describe(const Geo::ParticleEmitter& e, PSC& ps) {
			static_assert(ParticleProgram::kLifeSamples == Geo::ParticleEmitter::kLifeSamples && ParticleProgram::kMaxForces == Geo::ParticleEmitter::kMaxForces);
			auto program = std::make_shared<ParticleProgram>();
			float life = 0.0f, speed = 0.0f, size = 0.0f, bright = 1.0f;
			for (const Geo::ParticleBirth& b : *e.Births) {
				life = std::max(life, b.Life);
				speed = std::max(speed, glm::length(b.Velocity));
				size = std::max(size, b.Size);
				bright = std::max({ bright, b.Color.r, b.Color.g, b.Color.b });
			}
			const auto share = [](float v, float most) { return most > 1e-8f ? v / most : 0.0f; };
			program->Births.reserve(e.Births->size());
			for (const Geo::ParticleBirth& b : *e.Births) {
				const glm::vec4 color(glm::vec3(b.Color) / bright, b.Color.a);
				program->Births.push_back({ b.Position, share(b.Life, life), speed > 1e-8f ? b.Velocity / speed : glm::vec3(0.0f), share(b.Size, size),
					b.Normal, glm::packUnorm4x8(glm::clamp(color, 0.0f, 1.0f)) });
			}
			for (const Geo::ParticleForce& f : e.Forces)
				program->Forces.push_back({ f.Position, f.Radius, f.Axis, f.Type == Geo::ParticleForce::Kind::Vortex ? 1.0f : 0.0f, f.Strength, f.Pull, f.Lift });
			program->Jitter = e.Jitter;
			program->Wind = e.Wind;
			program->Push = e.Force;
			for (int i = 0; i < ParticleProgram::kLifeSamples; i++) {
				const glm::vec4& c = e.ColorOverLife[i];
				program->Color[i] = glm::vec4(glm::vec3(c) * e.Intensity * bright, c.a);
				program->Size[i] = std::max(e.SizeOverLife[i], 0.0f);
			}
			if (e.TrailLength > 0.0f && e.TrailWidth > 0.0f) {
				program->TrailLength = e.TrailLength;
				program->TrailWidth = e.TrailWidth;
				program->TrailEnd = e.TrailEnd;
				program->TrailPoints = e.TrailPoints;
			}
			program->Gas = { e.Gas.Fuel, e.Gas.Temperature, e.Gas.Smoke, e.Gas.Flow, e.Gas.Radius, e.Gas.InheritVelocity };
			program->ShowSprite = e.ShowSprite || (program->TrailPoints == 0 && e.Gas.Flow <= 0.0f);
			ps.Program = std::move(program);

			ps.Mode = PSC::RenderMode::Billboard;
			ps.Simulation = PSC::SimulationMode::GPU;
			ps.PreviewInEditor = true;
			ps.Looping = e.Loop; ps.Duration = e.Duration; ps.Delay = e.Delay;
			ps.Rate = e.Rate; ps.Burst = e.Burst; ps.MaxParticles = e.MaxParticles;
			if (ps.WorldSpace != e.WorldSpace) ps.Clear();   // (those alive are where the other space says)
			ps.WorldSpace = e.WorldSpace; ps.InheritVelocity = e.InheritVelocity;
			ps.Lifetime = glm::vec2(1.0f - e.LifeRandom, 1.0f) * life;
			ps.Speed = glm::vec2(1.0f - e.SpeedRandom, 1.0f) * speed;
			ps.StartSize = glm::vec2(1.0f - e.SizeRandom, 1.0f) * size;
			ps.EndSizeScale = 1.0f;
			ps.ConeAngle = e.Spread;
			ps.StartRotation = e.Rotation; ps.AngularSpeed = e.Spin;
			ps.StartColor = ps.MidColor = ps.EndColor = glm::vec4(1.0f);
			ps.MidPoint = 0.0f; ps.Intensity = 1.0f; ps.FadeIn = 0.0f;
			ps.GravityScale = e.Gravity; ps.Drag = e.Drag;
			ps.Turbulence = e.Turbulence; ps.TurbulenceSize = e.TurbulenceSize; ps.TurbulenceSpeed = e.TurbulenceSpeed;
			ps.CollideWithScene = e.CollideScene; ps.CollideWithGround = e.CollideGround;
			ps.GroundHeight = e.GroundHeight; ps.Bounce = e.Bounce; ps.CollisionRadius = e.CollisionRadius;
			ps.Lit = e.Shading == Geo::ParticleEmitter::Look::Lit;
			ps.AdditiveBlend = e.Shading == Geo::ParticleEmitter::Look::Additive;
			ps.CastShadow = e.CastShadow; ps.LightIntensity = e.LightIntensity; ps.LightCount = e.LightCount;
			ps.TexturePath = e.Image;
			ps.SheetColumns = e.Columns; ps.SheetRows = e.Rows; ps.SheetCycles = e.Cycles; ps.SheetRandomStart = e.RandomStart;
			ps.Softness = e.Softness; ps.BreakUp = e.BreakUp; ps.Stretch = e.Stretch;
		}
	}

	void ParticleEffect::Sync(bool playing) {
		if (m_Made == m_Description) return;
		m_Made = m_Description;
		std::vector<std::unique_ptr<PSC>> before = std::move(m_Emitters);
		std::vector<uint64_t> keys = std::move(m_Keys);
		m_Emitters.clear();
		m_Keys.clear();
		if (m_Description)
			for (const Geo::ParticleEmitter& e : *m_Description) {
				if (!e.Births || e.Births->empty()) continue;
				std::unique_ptr<PSC> ps;
				for (size_t i = 0; i < before.size() && !ps; i++)
					if (before[i] && keys[i] == e.Key) ps = std::move(before[i]);
				const bool made = !ps;
				if (made) ps = std::make_unique<PSC>();
				Describe(e, *ps);
				if (made) {
					ps->RandomState ^= static_cast<uint32_t>(e.Key * 2654435761ull + m_Emitters.size());
					if (m_Playing.value_or(playing)) ps->Play();
					ps->Emit(m_PendingEmit);
				}
				m_Emitters.push_back(std::move(ps));
				m_Keys.push_back(e.Key);
			}
		if (!m_Emitters.empty()) m_PendingEmit = 0;
		ShareRate();
	}

	void ParticleEffect::Play() {
		m_Playing = true;
		for (auto& ps : m_Emitters) ps->Play();
	}

	void ParticleEffect::Stop() {
		m_Playing = false;
		for (auto& ps : m_Emitters) ps->Stop();
	}

	void ParticleEffect::Emit(int count) {
		if (m_Emitters.empty()) m_PendingEmit += std::max(count, 0);
		for (auto& ps : m_Emitters) ps->Emit(count);
	}

	void ParticleEffect::SetRate(float rate) {
		m_Rate = std::max(rate, 0.0f);
		ShareRate();
	}

	void ParticleEffect::ShareRate() {
		if (!m_Rate || !m_Made) return;
		float total = 0.0f;
		for (const Geo::ParticleEmitter& e : *m_Made) if (e.Births && !e.Births->empty()) total += e.Rate;
		size_t i = 0;
		for (const Geo::ParticleEmitter& e : *m_Made) {
			if (!e.Births || e.Births->empty()) continue;
			m_Emitters[i++]->Rate = total > 0.0f ? e.Rate / total * *m_Rate : 0.0f;
		}
	}

	void ParticleEffect::Restart() {
		Idle = 0.0f;
		for (auto& ps : m_Emitters) { ps->Clear(); ps->EmitAccumulator = 0.0f; }
		Play();
	}

	size_t ParticleEffect::CountAlive() const {
		size_t count = 0;
		for (const auto& ps : m_Emitters) count += ps->CountAlive();
		return count;
	}

	bool ParticleEffect::IsPlaying() const {
		return std::any_of(m_Emitters.begin(), m_Emitters.end(), [](const auto& ps) { return ps->Playing; });
	}

	float ParticleEffect::LongestLife() const {
		float life = 0.0f;
		for (const auto& ps : m_Emitters) life = std::max(life, ps->Lifetime.y);
		return life;
	}

}
