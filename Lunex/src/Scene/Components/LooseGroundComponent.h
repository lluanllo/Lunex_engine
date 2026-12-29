#pragma once

/**
 * @file LooseGroundComponent.h
 * @brief Snow, sand, ash or mud on the ground round the entity: things sink in it, leave their print and push it to the
 * sides, and heaps stand at the angle of their material (LooseGroundSystem).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace Lunex {

	struct LooseGroundRuntime;

	struct LooseGroundComponent {
		enum class Shape {
			Layer = 0,   // as thick everywhere
			Heap         // a cone, highest in the middle
		};

		// ---- Where ----
		Shape Kind = Shape::Layer;
		glm::vec2 Size{ 10.0f, 10.0f };     // metres, x and z. It turns with the entity, but it is always level
		float Thickness = 0.25f;            // metres. Heap: in the middle
		float Uneven = 0.25f;               // how much the thickness changes from place to place, 0..1
		float Edge = 1.2f;                  // Layer: metres in which it gets thinner towards its edge
		float Reach = 3.0f;                 // metres over and under the entity where it looks for the ground
		float CellSize = 0.06f;             // of its simulation and its mesh
		// ---- What it is ----
		float Repose = 45.0f;               // degrees: steeper than this, it slides
		float PackedRepose = 65.0f;         // and once it is packed
		float Packs = 0.65f;                // share of its thickness that it can lose
		float Strength = 3000.0f;           // Pa that it holds when it is loose
		float ToSides = 0.08f;              // of what is pressed, how much goes to the sides instead of packing
		float Flow = 0.5f;                  // how fast it slides
		float Friction = 0.35f;             // of what lies on it
		float Slows = 0.6f;                 // how much it slows characters down when it is knee deep
		float Falls = 0.0f;                 // centimetres that fall on it each minute while playing; negative: it melts
		float WindFrom = 5.0f;              // m/s of a force field's air that begins to carry it
		float Drifts = 1.0f;                // how fast it carries it; 0: never
		// ---- What breaks off it ----
		float Lumps = 0.6f;                 // of what is pushed aside, how much flies as lumps and grains, 0..1
		float LumpSize = 0.032f;            // metres across, of a common one
		float LumpsStay = 0.85f;            // share of them that is still seen once it lies there
		// ---- Look (when the entity has no material of its own) ----
		glm::vec3 Color{ 0.86f, 0.89f, 0.94f };
		glm::vec3 PackedColor{ 0.62f, 0.70f, 0.82f };
		float Roughness = 0.7f;
		float Glow = 0.35f;                 // light that goes through it
		float Sparkle = 0.5f;
		float Grain = 0.012f;               // metres, of the small bumps that are only drawn
		float Dust = 1.0f;                  // how much flies when something moves in it
		std::string Surface = "Snow";       // what footsteps sound like on it

		// ---- Not saved ----
		std::shared_ptr<LooseGroundRuntime> Runtime;   // not copied

		LooseGroundComponent() = default;
		LooseGroundComponent(const LooseGroundComponent& o) { *this = o; }
		LooseGroundComponent(LooseGroundComponent&&) = default;
		LooseGroundComponent& operator=(LooseGroundComponent&&) = default;
		LooseGroundComponent& operator=(const LooseGroundComponent& o);
	};
#define LNX_LOOSE_GROUND_FIELDS(F) F(Size) F(Thickness) F(Uneven) F(Edge) F(Reach) F(CellSize) F(Repose) F(PackedRepose) F(Packs) F(Strength) F(ToSides) F(Flow) F(Friction) F(Slows) F(Falls) F(WindFrom) F(Drifts) F(Lumps) F(LumpSize) F(LumpsStay) \
	F(Color) F(PackedColor) F(Roughness) F(Glow) F(Sparkle) F(Grain) F(Dust) F(Surface)

	enum class LooseGroundPreset { Snow = 0, OldSnow, Sand, WetSand, Ash, Mud, Gravel, Count };
	const char* LooseGroundPresetName(LooseGroundPreset preset);
	// The one that is most like it: what scenes from before the lumps get theirs from
	LooseGroundPreset LooseGroundPresetLike(const LooseGroundComponent& component);
	void ApplyLooseGroundPreset(LooseGroundComponent& component, LooseGroundPreset preset);   // what it is and how it looks, not where

}
