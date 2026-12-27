#pragma once

/**
 * @file WaterComponents.h
 * @brief Water: a lake, a river along a curve, a jet, or a spill: a thread of it that follows a curve. Its surface is a
 * mesh that moves with what touches it, and what is lighter than it floats (WaterSystem).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>

namespace Lunex {

	struct WaterRuntime;

	struct WaterComponent {
		enum class Shape {
			Lake = 0,    // a rectangle: the ground gives it its outline
			River,       // along a curve
			Jet,         // it comes out of the entity, forwards, and falls
			Spill        // a thread along a curve: it lies on the ground where there is some, and falls where there is none
		};

		Shape Kind = Shape::Lake;
		// ---- Where ----
		glm::vec2 Size{ 10.0f, 10.0f };     // Lake: metres
		uint64_t Curve = 0;                 // River, Spill: entity with a Curve; 0: this one
		float Width = 4.0f;                 // River, Spill
		float Radius = 0.08f;               // Jet. Spill: how thick it is
		float Reach = 3.0f;                 // Jet: seconds that its water flies at most
		float Depth = 1.5f;                 // metres at most: the ground may leave it less
		float CellSize = 0.25f;             // of its simulation and its mesh
		// ---- Movement ----
		float Speed = 1.0f;                 // m/s. River: on average, where it is level. Jet, Spill: as it comes out
		bool Flowing = true;                // Jet, Spill: its tap is open. What already came out goes on
		bool StartsEmpty = false;           // Jet, Spill: when the game starts there is no water yet: it comes
		float Turbulence = 1.0f;            // how much the current ruffles it
		float Waves = 0.03f;                // metres, those of the wind
		float WaveLength = 2.5f;            // and how long they are
		float Wind = 30.0f;                 // degrees: where it blows to
		float Damping = 0.25f;              // of the waves that things make, 1/s
		bool OpenEdges = false;             // Lake: waves go on out of it instead of coming back
		bool OnlyBasins = false;            // Lake: only where the ground closes round it, like the basin of a fountain; not what would run out of its rectangle
		// ---- What is in it ----
		float Density = 1000.0f;            // kg per cubic metre
		float Drag = 1.0f;                  // how much it holds back what moves in it
		bool Floats = true;                 // it pushes bodies
		// ---- Look ----
		glm::vec3 Color{ 0.02f, 0.12f, 0.13f };
		float Clarity = 3.0f;               // metres until nothing is seen through it
		glm::vec3 FoamColor{ 0.9f, 0.95f, 0.97f };
		float Foam = 1.0f;
		float FoamLife = 3.0f;              // seconds
		float Ripples = 0.35f;              // of the small waves that are only drawn
		float RippleSize = 0.7f;            // metres
		float Roughness = 0.05f;
		float Refraction = 1.0f;
		float Caustics = 1.0f;              // the light that its waves gather on what is under it
		float Sound = 1.0f;                 // how loud its current, its fall and what falls into it are (0 = silent)

		// ---- Not saved ----
		std::shared_ptr<WaterRuntime> Runtime;   // not copied

		WaterComponent() = default;
		WaterComponent(const WaterComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		WaterComponent(WaterComponent&&) = default;
		WaterComponent& operator=(WaterComponent&&) = default;
		WaterComponent& operator=(const WaterComponent& o);
	};
#define LNX_WATER_FIELDS(F) F(Size) F(Curve) F(Width) F(Radius) F(Reach) F(Depth) F(CellSize) F(Speed) F(Turbulence) F(Waves) F(WaveLength) F(Wind) F(Damping) F(OpenEdges) F(OnlyBasins) \
	F(Density) F(Drag) F(Floats) F(Color) F(Clarity) F(FoamColor) F(Foam) F(FoamLife) F(Ripples) F(RippleSize) F(Roughness) F(Refraction) F(Flowing) F(StartsEmpty) F(Caustics) F(Sound)

	enum class WaterPreset { Clear = 0, Pond, River, Sea, Mud, Count };
	const char* WaterPresetName(WaterPreset preset);
	void ApplyWaterPreset(WaterComponent& component, WaterPreset preset);   // only how it looks and how thick it is

}
