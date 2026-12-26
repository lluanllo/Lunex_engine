#include "stpch.h"
#include "GasPresets.h"

namespace Lunex::GasPresets {

	namespace {
		using Shape = GasSourceComponent::SourceShape;

		using PSC = ParticleSystemComponent;

		// Points of fire: small, bright, drawn along their motion
		PSC Sparks(float size, float glow) {
			PSC p;
			p.Simulation = PSC::SimulationMode::GPU;
			p.AdditiveBlend = true;
			p.StartSize = { size * 0.5f, size };
			p.EndSizeScale = 0.4f;
			p.StartColor = { 1.0f, 0.72f, 0.35f, 1.0f };
			p.MidColor = { 1.0f, 0.4f, 0.1f, 1.0f };
			p.MidPoint = 0.4f;
			p.EndColor = { 0.8f, 0.12f, 0.02f, 0.0f };
			p.Intensity = glow;
			p.Stretch = 0.02f;
			p.Softness = 0.0f;
			return p;
		}

		constexpr Preset kPresets[] = {
			{ "Campfire", "A fire on the ground with a little smoke", [](Setup& s) {
				s.Size = { 1.8f, 2.8f, 1.8f };
				s.Domain.Resolution = 144;
				Source fire{ "Flames", { 0.0f, 0.12f, 0.0f }, { 0.6f, 0.16f, 0.6f }, {} };
				fire.Settings.Shape = Shape::Disc;
				s.Sources.push_back(fire);
				Emitter embers{ "Embers", { 0.0f, 0.2f, 0.0f }, Sparks(0.028f, 10.0f), {} };
				auto& p = embers.Particles;
				p.Rate = 22.0f; p.MaxParticles = 100; p.Shape = PSC::EmitterShape::Sphere; p.ShapeRadius = 0.22f;
				p.Lifetime = { 0.8f, 2.6f }; p.Speed = { 0.1f, 0.5f }; p.GravityScale = 0.05f; p.Drag = 0.1f; p.GasPull = 7.0f;
				p.Turbulence = 2.0f; p.TurbulenceSize = 0.4f; p.TurbulenceSpeed = 1.0f;
				s.Emitters.push_back(embers);
			} },
			{ "Explosion", "A blast that rolls up into a cloud of smoke and goes around what it meets", [](Setup& s) {
				s.Size = { 10.0f, 9.0f, 10.0f };
				auto& d = s.Domain;
				d.Resolution = 176;
				d.BurnRate = 8.0f; d.Heat = 0.5f; d.Soot = 1.2f; d.Expansion = 0.95f; d.Cooling = 5.0f;
				d.Lift = 1.0f; d.Swirl = 0.8f; d.Turbulence = 40.0f; d.TurbulenceSize = 0.8f; d.AirDrag = 0.6f; d.SmokeFade = 0.3f;
				d.SmokeColor = { 0.3f, 0.28f, 0.26f }; d.SmokeDensity = 5.0f; d.FlameTemperature = 1850.0f; d.FireIntensity = 4.0f;
				Source blast{ "Blast", { 0.0f, 0.7f, 0.0f }, { 1.3f, 1.3f, 1.3f }, {} };
				auto& b = blast.Settings;
				b.Fuel = 5.0f; b.Temperature = 1.2f; b.Smoke = 0.4f; b.Flow = 90.0f; b.Velocity = { 0.0f, 3.0f, 0.0f }; b.Burst = 16.0f;
				b.BreakUp = 0.8f; b.BreakUpSize = 0.45f; b.Duration = 0.07f;
				b.Force = 450.0f; b.ForceRadius = 6.0f;
				s.Sources.push_back(blast);
				Emitter sparks{ "Sparks", { 0.0f, 0.7f, 0.0f }, Sparks(0.045f, 14.0f), {} };
				auto& p = sparks.Particles;
				p.Looping = false; p.Duration = 1.0f; p.Rate = 0.0f; p.Burst = 220; p.MaxParticles = 220; p.Shape = PSC::EmitterShape::Sphere; p.ShapeRadius = 0.4f;
				p.Lifetime = { 0.5f, 1.8f }; p.Speed = { 5.0f, 20.0f }; p.GravityScale = 0.8f; p.Drag = 1.1f; p.GasPull = 1.0f; p.CollideWithScene = true; p.Bounce = 0.35f;
				s.Emitters.push_back(sparks);
				// (each piece leaves a trail of fire and smoke behind)
				Emitter debris{ "Debris", { 0.0f, 0.7f, 0.0f }, {}, GasSourceComponent{} };
				auto& q = debris.Particles;
				q.Simulation = PSC::SimulationMode::GPU;
				q.Looping = false; q.Duration = 1.0f; q.Rate = 0.0f; q.Burst = 16; q.MaxParticles = 16; q.Shape = PSC::EmitterShape::Cone; q.ConeAngle = 80.0f; q.ShapeRadius = 0.4f;
				q.Lifetime = { 1.0f, 2.2f }; q.Speed = { 7.0f, 13.0f }; q.GravityScale = 1.0f; q.Drag = 0.15f; q.CollideWithScene = true; q.Bounce = 0.3f;
				q.StartSize = { 0.05f, 0.14f }; q.EndSizeScale = 1.0f; q.Lit = true; q.Softness = 0.0f;
				q.StartColor = { 0.05f, 0.045f, 0.04f, 1.0f }; q.EndColor = { 0.05f, 0.045f, 0.04f, 0.0f };
				auto& f = *debris.Feeds;
				f.Shape = Shape::Particles; f.ParticleRadius = 0.2f; f.Fuel = 1.2f; f.Temperature = 1.1f; f.Smoke = 0.5f; f.Flow = 60.0f; f.InheritVelocity = 0.25f;
				s.Emitters.push_back(debris);
			} },
			{ "Smoke Column", "Thick smoke that rises and leans with the wind", [](Setup& s) {
				s.Size = { 4.0f, 7.0f, 4.0f };
				auto& d = s.Domain;
				d.Resolution = 160;
				d.Lift = 1.2f; d.Cooling = 0.2f; d.Swirl = 0.5f; d.Turbulence = 6.0f; d.TurbulenceSize = 0.5f; d.Wind = { 0.35f, 0.0f, 0.0f }; d.AirDrag = 0.2f;
				d.SmokeColor = { 0.55f, 0.53f, 0.5f }; d.SmokeDensity = 6.0f; d.SmokeFade = 0.05f; d.FireIntensity = 0.0f;
				Source smoke{ "Smoke", { 0.0f, 0.2f, 0.0f }, { 0.8f, 0.3f, 0.8f }, {} };
				auto& b = smoke.Settings;
				b.Shape = Shape::Disc; b.Fuel = 0.0f; b.Temperature = 0.3f; b.Smoke = 1.0f; b.Flow = 8.0f; b.Velocity = { 0.0f, 0.8f, 0.0f };
				s.Sources.push_back(smoke);
			} },
			{ "Flamethrower", "A jet of fire: turn the source to aim it", [](Setup& s) {
				s.Size = { 7.0f, 3.5f, 3.0f };
				auto& d = s.Domain;
				d.Resolution = 224;
				d.BurnRate = 3.5f; d.Heat = 0.8f; d.Soot = 0.35f; d.Expansion = 1.0f; d.Cooling = 3.0f; d.Turbulence = 40.0f; d.TurbulenceSize = 0.3f; d.Swirl = 0.7f; d.FireIntensity = 3.0f;
				Source jet{ "Nozzle", { -3.1f, 1.1f, 0.0f }, { 0.3f, 0.3f, 0.3f }, {} };
				auto& b = jet.Settings;
				b.Fuel = 2.0f; b.Temperature = 0.9f; b.Flow = 90.0f; b.Velocity = { 16.0f, 0.6f, 0.0f }; b.BreakUp = 0.25f;
				s.Sources.push_back(jet);
			} },
			{ "Dust Burst", "Dust thrown up by something heavy that lands", [](Setup& s) {
				s.Size = { 6.0f, 2.6f, 6.0f };
				auto& d = s.Domain;
				d.Resolution = 160;
				d.Lift = 0.0f; d.SmokeWeight = 0.1f; d.Swirl = 0.4f; d.Turbulence = 8.0f; d.TurbulenceSize = 0.5f; d.AirDrag = 1.0f; d.SmokeFade = 0.5f;
				d.SmokeColor = { 0.68f, 0.58f, 0.45f }; d.SmokeDensity = 3.0f; d.FireIntensity = 0.0f;
				Source dust{ "Dust", { 0.0f, 0.15f, 0.0f }, { 1.8f, 0.3f, 1.8f }, {} };
				auto& b = dust.Settings;
				b.Shape = Shape::Disc; b.Fuel = 0.0f; b.Temperature = 0.0f; b.Smoke = 2.0f; b.Flow = 90.0f; b.Velocity = { 0.0f, 2.0f, 0.0f }; b.Burst = 12.0f; b.Duration = 0.2f;
				s.Sources.push_back(dust);
			} },
		};
	}

	std::span<const Preset> All() { return kPresets; }

}
