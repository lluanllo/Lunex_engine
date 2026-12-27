#pragma once

/**
 * @file GasComponents.h
 * @brief Fire, smoke and explosions simulated in real time. A Gas Domain is a box of voxels (the entity's transform
 * places and stretches it) with temperature, fuel, smoke and velocity in each; Gas Sources, any entities inside it,
 * feed it. The simulation and the drawing are the Vulkan renderer's (SceneRenderer/Gas); GasSystem moves the time.
 */

#include <glm/glm.hpp>

#include <cstdint>

namespace Lunex {

	struct GasDomainComponent {
		// ---- Domain ----
		int Resolution = 128;                 // voxels along the longest side
		bool PreviewInEditor = true;
		float TimeScale = 1.0f;
		bool OpenTop = true, OpenSides = true, OpenBottom = false;
		bool Collide = true;                  // the meshes of the scene inside it are obstacles

		// ---- Burning ----
		float Ignition = 0.25f;               // temperature the fuel burns from (1 = the flame's)
		float BurnRate = 5.0f;                // share of the fuel that burns per second
		float Heat = 1.6f;                    // temperature each unit of fuel gives
		float Soot = 0.7f;                    // smoke each unit of fuel leaves
		float Expansion = 1.0f;               // how much the gas grows where it burns
		float Cooling = 3.2f;                 // hot gas cools faster than warm gas

		// ---- Motion ----
		float Lift = 0.8f;                    // hot gas rises
		float SmokeWeight = 0.05f;            // smoke falls
		float Swirl = 1.0f;                   // keeps the eddies the voxels are too big for
		float Turbulence = 16.0f, TurbulenceSize = 0.22f;   // m/s2, m
		glm::vec3 Wind{ 0.0f };               // m/s
		float AirDrag = 0.15f;                // how fast it takes the speed of the wind
		float SmokeFade = 0.12f;              // share of the smoke lost per second

		// ---- Look ----
		glm::vec3 SmokeColor{ 0.32f, 0.3f, 0.28f };   // share of the light it scatters
		float SmokeDensity = 6.0f;            // light it stops per meter where there is one unit of smoke
		float Anisotropy = 0.35f;
		float FlameTemperature = 1800.0f;     // kelvin of temperature 1: the color of the fire
		glm::vec3 FireTint{ 1.0f };
		float FireIntensity = 2.2f;           // brightness of a thick flame
		float LightIntensity = 1.0f;          // light the fire gives to the scene
		bool LightShadows = true;
		bool CastShadow = true;               // the smoke stops the light of the sun

		// ---- Runtime (not serialized) ----
		struct Runtime {
			uint64_t Id = 0;                  // of its voxels in the renderer
			uint32_t Epoch = 0;               // raised to empty it
			double Time = 0.0;                // seconds simulated
			glm::ivec2 Voxels{ 0 };           // in use and in all, a few frames ago
		} State;
		void Restart() { State.Epoch++; State.Time = 0.0; }

		GasDomainComponent() = default;
		// (the registry moves components when another one is removed: its fire goes along)
		GasDomainComponent(GasDomainComponent&&) = default;
		GasDomainComponent& operator=(GasDomainComponent&&) = default;
		// A copy starts empty with voxels of its own
		GasDomainComponent(const GasDomainComponent& other) { *this = other; }
		GasDomainComponent& operator=(const GasDomainComponent& other);
	};

	struct GasSourceComponent {
		enum class SourceShape { Sphere = 0, Box, Disc, Particles };

		SourceShape Shape = SourceShape::Sphere;   // a unit shape stretched by the entity's transform. Particles: the
		                                           // ones of its GPU emitter, each along the way it makes
		float Fuel = 1.0f;
		float Temperature = 1.0f;
		float Smoke = 0.0f;
		float Flow = 12.0f;                   // how fast it fills its shape (per second)
		glm::vec3 Velocity{ 0.0f, 1.0f, 0.0f };   // m/s, in the entity's axes
		float Burst = 0.0f;                   // m/s outward from its middle
		float InheritVelocity = 1.0f;         // of the entity, or of the particle, as it moves
		float ParticleRadius = 0.1f;          // meters of gas around each particle
		float BreakUp = 0.5f, BreakUpSize = 0.15f;   // noise that eats its shape; meters
		float Delay = 0.0f;                   // seconds
		float Duration = 0.0f;                // seconds it feeds (0 = always)
		float Repeat = 0.0f;                  // seconds from one start to the next (0 = once)
		bool Enabled = true;
		float Force = 0.0f, ForceRadius = 5.0f;   // N s that it pushes bodies with each time it starts, and how far (metres)
		float Sound = 1.0f;                   // how loud its fire is, and the bang of a blast (0 = silent)

		// ---- Runtime (not serialized) ----
		double Age = 0.0;
		// Feeding at its present age
		bool IsFeeding() const;
		// It began to feed between that age and its present one
		bool StartedSince(double before) const;
		// It feeds for a moment: a blast, not a fire
		bool IsBlast() const { return Force > 0.0f || (Burst >= 2.0f && Duration > 0.0f && Duration <= 0.6f); }
	};

	// Serialized fields (the enums are handled separately)
#define LNX_GAS_DOMAIN_FIELDS(F) F(Resolution) F(PreviewInEditor) F(TimeScale) F(OpenTop) F(OpenSides) F(OpenBottom) F(Collide) \
	F(Ignition) F(BurnRate) F(Heat) F(Soot) F(Expansion) F(Cooling) F(Lift) F(SmokeWeight) F(Swirl) F(Turbulence) F(TurbulenceSize) \
	F(Wind) F(AirDrag) F(SmokeFade) F(SmokeColor) F(SmokeDensity) F(Anisotropy) F(FlameTemperature) F(FireTint) F(FireIntensity) \
	F(LightIntensity) F(LightShadows) F(CastShadow)
#define LNX_GAS_SOURCE_FIELDS(F) F(Fuel) F(Temperature) F(Smoke) F(Flow) F(Velocity) F(Burst) F(InheritVelocity) F(ParticleRadius) F(BreakUp) \
	F(BreakUpSize) F(Delay) F(Duration) F(Repeat) F(Enabled) F(Force) F(ForceRadius) F(Sound)

}
