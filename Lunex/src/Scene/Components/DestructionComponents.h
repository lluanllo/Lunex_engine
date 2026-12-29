#pragma once

/**
 * @file DestructionComponents.h
 * @brief Destructible: an object that breaks into pieces where it is hit. The pieces are cut in advance and hang from
 * each other; a hit cuts the links around it, and what is left with nothing under it falls (DestructionSystem).
 */

#include "Geometry/Operations/MeshFracture.h"

#include <cstdint>
#include <memory>
#include <string>

namespace Lunex {

	struct DestructionRuntime;

	struct DestructibleComponent {
		enum class Support {
			Touching = 0,   // the pieces that touch the ground, a wall or anything static hold the rest
			Bottom,         // its lowest pieces
			Itself          // what is left of it never falls: only what a hit takes out
		};

		// ---- Pieces ----
		int Pieces = 40;
		int Seed = 1;
		Geo::FractureSettings::Pattern Pattern = Geo::FractureSettings::Pattern::Even;
		std::string InsideMaterial;        // .lumat of the cut faces; empty: the one of the object
		float InsideScale = 1.0f;          // metres one repetition of its texture covers
		// ---- Strength ----
		float Strength = 150.0f;           // impulse (N s) that cuts one square metre between two pieces
		float Carries = 400.0f;            // kPa a link bears before the weight on it breaks it; 0: any weight
		bool WearsOut = true;              // hits that break nothing add up
		Support HeldBy = Support::Touching;   // (static objects: a dynamic one is held by nothing)
		float Density = 2400.0f;           // kg per cubic metre (an object with a dynamic body shares its mass out)
		// ---- Loose pieces ----
		float Lifetime = 25.0f;            // seconds a piece stays once it lies still; 0: for good
		bool PiecesCollide = true;         // with each other (never: many more of them for the same time)
		// ---- When it breaks ----
		std::string Effect;                // .luprefab placed at the hit: dust, sparks, a sound

		// ---- Not saved ----
		float Explode = 0.0f;              // the editor shows its pieces apart
		bool Inspected = false;            // the editor wants the pieces this frame
		std::shared_ptr<DestructionRuntime> Runtime;   // not copied
		bool Follows = false;              // another machine decides what breaks (SetDamage); not copied

		DestructibleComponent() = default;
		DestructibleComponent(const DestructibleComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		DestructibleComponent(DestructibleComponent&&) = default;
		DestructibleComponent& operator=(DestructibleComponent&&) = default;
		DestructibleComponent& operator=(const DestructibleComponent& o);

		Geo::FractureSettings Settings() const {
			Geo::FractureSettings s;
			s.Pieces = Pieces;
			s.Seed = static_cast<uint32_t>(Seed);
			s.Shape = Pattern;
			s.InsideScale = InsideScale;
			return s;
		}
	};
#define LNX_DESTRUCTIBLE_FIELDS(F) F(Pieces) F(Seed) F(InsideMaterial) F(InsideScale) F(Strength) F(Carries) F(WearsOut) F(Density) F(Lifetime) F(PiecesCollide) F(Effect)

	// What it is made of: sets how it breaks, how much it bears and what it weighs
	enum class DestructiblePreset { Concrete = 0, Brick, Rock, Wood, Glass, Ice, Count };
	const char* DestructiblePresetName(DestructiblePreset preset);
	void ApplyDestructiblePreset(DestructibleComponent& component, DestructiblePreset preset);

}
