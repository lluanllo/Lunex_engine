#include "stpch.h"
#include "ParticlePresets.h"

namespace Lunex::ParticlePresets {

	namespace {
		using PSC = ParticleSystemComponent;

		constexpr Preset kPresets[] = {
			{ "Fire", "Flames that rise and break up", [](PSC& p) {   // (not additive: it would be lost in daylight)
				p.Rate = 70.0f; p.MaxParticles = 400;
				p.Shape = PSC::EmitterShape::Cone; p.ShapeRadius = 0.28f; p.ConeAngle = 6.0f;
				p.Lifetime = { 0.7f, 1.4f }; p.Speed = { 1.0f, 1.9f }; p.StartSize = { 0.55f, 0.95f }; p.EndSizeScale = 0.4f; p.AngularSpeed = { -40.0f, 40.0f };
				p.StartColor = { 1.0f, 0.42f, 0.1f, 0.55f }; p.MidColor = { 1.0f, 0.2f, 0.03f, 0.5f }; p.MidPoint = 0.4f; p.EndColor = { 0.25f, 0.02f, 0.01f, 0.0f };
				p.Intensity = 1.7f; p.FadeIn = 0.15f; p.BreakUp = 0.95f; p.GravityScale = -0.2f; p.Drag = 0.4f; p.Turbulence = 2.5f; p.TurbulenceSize = 0.7f; p.TurbulenceSpeed = 1.2f;
				p.LightIntensity = 0.5f; p.LightCount = 4;
			} },
			{ "Smoke", "A column of smoke lit by the scene", [](PSC& p) {
				p.Rate = 22.0f; p.MaxParticles = 400;
				p.Shape = PSC::EmitterShape::Cone; p.ShapeRadius = 0.25f; p.ConeAngle = 9.0f;
				p.Lifetime = { 4.0f, 6.0f }; p.Speed = { 1.1f, 1.7f }; p.StartSize = { 0.7f, 1.1f }; p.EndSizeScale = 3.2f; p.AngularSpeed = { -15.0f, 15.0f };
				p.StartColor = { 0.2f, 0.19f, 0.18f, 0.6f }; p.EndColor = { 0.45f, 0.45f, 0.46f, 0.0f };
				p.FadeIn = 0.1f; p.BreakUp = 0.95f; p.Softness = 0.8f; p.GravityScale = -0.03f; p.Drag = 0.2f; p.Turbulence = 0.9f; p.TurbulenceSize = 1.6f;
				p.Lit = true; p.CastShadow = true;
			} },
			{ "Sparks", "Bright sparks that bounce on the scene", [](PSC& p) {
				p.Rate = 400.0f; p.MaxParticles = 2000;
				p.Shape = PSC::EmitterShape::Cone; p.ShapeRadius = 0.05f; p.ConeAngle = 35.0f;
				p.Lifetime = { 0.8f, 2.0f }; p.Speed = { 3.0f, 7.0f }; p.StartSize = { 0.025f, 0.05f }; p.EndSizeScale = 0.4f; p.AngularSpeed = { 0.0f, 0.0f };
				p.StartColor = { 1.0f, 0.8f, 0.45f, 1.0f }; p.EndColor = { 1.0f, 0.2f, 0.03f, 0.0f };
				p.Intensity = 8.0f; p.Stretch = 0.03f; p.Softness = 0.0f; p.GravityScale = 1.0f; p.Drag = 0.3f; p.CollideWithScene = true; p.Bounce = 0.45f;
				p.AdditiveBlend = true; p.LightIntensity = 0.04f; p.LightCount = 12;
			} },
			{ "Burst Of Embers", "Thousands of embers at once, every few seconds", [](PSC& p) {
				p.Rate = 0.0f; p.Burst = 6000; p.Duration = 4.0f; p.MaxParticles = 12000;
				p.Shape = PSC::EmitterShape::Sphere; p.ShapeRadius = 0.3f;
				p.Lifetime = { 1.5f, 3.5f }; p.Speed = { 1.0f, 9.0f }; p.StartSize = { 0.03f, 0.07f }; p.EndSizeScale = 0.3f;
				p.StartColor = { 1.0f, 0.75f, 0.35f, 1.0f }; p.EndColor = { 0.9f, 0.1f, 0.02f, 0.0f };
				p.Intensity = 6.0f; p.Stretch = 0.015f; p.Softness = 0.0f; p.GravityScale = 0.35f; p.Drag = 1.4f; p.Turbulence = 5.0f; p.TurbulenceSize = 1.5f; p.CollideWithScene = true; p.Bounce = 0.3f;
				p.AdditiveBlend = true; p.LightIntensity = 0.08f; p.LightCount = 24;
			} },
			{ "Dust In The Air", "Motes that float in a room and show the light", [](PSC& p) {
				p.Rate = 120.0f; p.MaxParticles = 2000; p.Duration = 10.0f;
				p.Shape = PSC::EmitterShape::Box; p.BoxSize = { 8.0f, 4.0f, 8.0f };
				p.Lifetime = { 8.0f, 14.0f }; p.Speed = { 0.0f, 0.05f }; p.StartSize = { 0.012f, 0.03f }; p.EndSizeScale = 1.0f;
				p.StartColor = { 1.0f, 0.97f, 0.9f, 0.7f }; p.EndColor = { 1.0f, 0.97f, 0.9f, 0.0f };
				p.FadeIn = 0.2f; p.GravityScale = 0.0f; p.Drag = 0.8f; p.Turbulence = 0.12f; p.TurbulenceSize = 2.5f; p.TurbulenceSpeed = 0.1f; p.Softness = 0.05f;
				p.Lit = true;
			} },
			{ "Snow", "Snow that settles on what the camera sees", [](PSC& p) {
				p.Rate = 2500.0f; p.MaxParticles = 30000; p.Duration = 10.0f;
				p.Shape = PSC::EmitterShape::Box; p.BoxSize = { 30.0f, 1.0f, 30.0f };
				p.Lifetime = { 9.0f, 12.0f }; p.Speed = { -1.2f, -0.6f }; p.StartSize = { 0.03f, 0.07f }; p.EndSizeScale = 1.0f;
				p.StartColor = { 0.95f, 0.97f, 1.0f, 0.95f }; p.EndColor = { 0.95f, 0.97f, 1.0f, 0.0f }; p.MidColor = { 0.95f, 0.97f, 1.0f, 0.95f }; p.MidPoint = 0.85f;
				p.GravityScale = 0.08f; p.Drag = 0.6f; p.Turbulence = 0.9f; p.TurbulenceSize = 4.0f; p.CollideWithScene = true; p.Bounce = 0.0f; p.Softness = 0.0f;
				p.Lit = true;
			} },
			{ "Rain", "Streaks of rain", [](PSC& p) {
				p.Rate = 9000.0f; p.MaxParticles = 20000; p.Duration = 10.0f;
				p.Shape = PSC::EmitterShape::Box; p.BoxSize = { 30.0f, 1.0f, 30.0f };
				p.Lifetime = { 1.4f, 1.6f }; p.Speed = { -15.0f, -12.0f }; p.StartSize = { 0.015f, 0.025f }; p.EndSizeScale = 1.0f; p.AngularSpeed = { 0.0f, 0.0f };
				p.StartColor = { 0.75f, 0.82f, 0.9f, 0.45f }; p.EndColor = { 0.75f, 0.82f, 0.9f, 0.35f };
				p.Stretch = 0.045f; p.GravityScale = 0.3f; p.Drag = 0.0f; p.CollideWithScene = true; p.Bounce = 0.12f; p.Softness = 0.0f;
				p.Lit = true;
			} },
			{ "Magic", "Glowing swirls around a point", [](PSC& p) {
				p.Rate = 900.0f; p.MaxParticles = 4000;
				p.Shape = PSC::EmitterShape::Sphere; p.ShapeRadius = 0.7f;
				p.Lifetime = { 1.5f, 3.0f }; p.Speed = { 0.1f, 0.5f }; p.StartSize = { 0.03f, 0.07f }; p.EndSizeScale = 0.1f;
				p.StartColor = { 0.35f, 0.75f, 1.0f, 1.0f }; p.MidColor = { 0.6f, 0.35f, 1.0f, 0.9f }; p.MidPoint = 0.5f; p.EndColor = { 1.0f, 0.25f, 0.7f, 0.0f };
				p.Intensity = 1.6f; p.FadeIn = 0.1f; p.GravityScale = -0.05f; p.Drag = 0.9f; p.Turbulence = 5.0f; p.TurbulenceSize = 0.9f; p.TurbulenceSpeed = 0.6f; p.Softness = 0.05f;
				p.AdditiveBlend = true; p.LightIntensity = 0.12f; p.LightCount = 12;
			} },
		};
	}

	std::span<const Preset> All() { return kPresets; }

	void Apply(ParticleSystemComponent& ps, const Preset& preset) {
		ParticleSystemComponent settings;
		settings.Simulation = PSC::SimulationMode::GPU;
		settings.PreviewInEditor = ps.PreviewInEditor;
		preset.Apply(settings);
		ps.Clear();
		ps = settings;   // (copies the settings alone)
		ps.Play();
	}

}
