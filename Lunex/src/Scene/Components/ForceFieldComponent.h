#pragma once

/**
 * @file ForceFieldComponent.h
 * @brief Wind, a push, a magnet, a whirlwind, eddies or thick air, in a place of the scene or in all of it. The entity
 * gives the place, the size (its scale) and the way (its forward axis, or up for a whirlwind). ForceFieldSystem moves the
 * bodies; cloth, soft bodies, water, particles and gas ask it.
 */

#include "Physics/Fields/ForceField.h"

#include <glm/glm.hpp>

namespace Lunex {

	struct ForceFieldComponent {
		using FieldKind = ForceField::Kind;
		using FieldArea = ForceField::Area;

		FieldKind Kind = FieldKind::Wind;
		FieldArea Area = FieldArea::Box;
		bool Enabled = true;
		float Strength = 8.0f;               // m/s of the air (Wind, Vortex, Turbulence), m/s2 (Push, Attract: negative pushes away), 1/s (Thick)
		float Falloff = 0.5f;                // 0: the same up to its edge; 1: from all in the middle to nothing at the edge
		float Gusts = 0.35f;                 // Wind: share of its speed that comes and goes
		float DetailSize = 4.0f;             // metres, of the gusts and of the eddies
		float Pull = 2.0f, Lift = 3.0f;      // Vortex, m/s: inwards and along its axis
		float Grip = 1.0f;                   // times what the air really pushes a body with
		bool StoppedByWalls = true;          // something solid and still in between shelters bodies, cloth and soft bodies
		bool OnBodies = true, OnCloth = true, OnSoft = true, OnParticles = true, OnGas = true, OnWater = true, OnGround = true, OnPlants = true;

		double Time = 0.0;                   // seconds it has blown (not saved)
	};
#define LNX_FORCE_FIELD_FIELDS(F) F(Enabled) F(Strength) F(Falloff) F(Gusts) F(DetailSize) F(Pull) F(Lift) F(Grip) F(StoppedByWalls) \
	F(OnBodies) F(OnCloth) F(OnSoft) F(OnParticles) F(OnGas) F(OnWater) F(OnGround) F(OnPlants)

}
