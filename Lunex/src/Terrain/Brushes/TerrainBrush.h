#pragma once

/**
 * @file TerrainBrush.h
 * @brief The sculpt brushes of the terrain. A stroke is a series of dabs (one every Spacing x
 * Radius along the mouse path); each dab changes the heights inside its radius, weighted by the
 * falloff curve, the strength, the pen pressure and the brush texture (BrushTexture.h).
 *
 * Brushes are listed in a table (Brushes()): adding one is adding its entry and its function.
 */

#include "Terrain/Heightfield.h"
#include "Terrain/Brushes/BrushTexture.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex::Terrain {

	enum class BrushType : uint8_t {
		Draw = 0,          // raise (Ctrl: lower)
		Smooth,            // average with the neighbours
		Flatten,           // towards the mean height under the brush (Ctrl: away from it)
		Level,             // towards the height where the stroke started
		Sharpen,           // away from the neighbours: crisper ridges and valleys (Ctrl: smooth)
		Noise,             // fractal noise (Ctrl: carved)
		Terrace,           // steps of a fixed height
		Grab,              // the ground under the cursor follows the mouse up and down
		ThermalErosion,    // material slides down slopes steeper than the talus angle
		HydraulicErosion,  // water drops carve channels and leave sediment below
		Count
	};

	enum class BrushFalloff : uint8_t { Smooth = 0, Sphere, Root, Sharp, Linear, Constant, Count };

	struct BrushSettings {
		BrushType Type = BrushType::Draw;
		float Radius = 8.0f;          // world units
		float Strength = 0.5f;        // 0..1
		BrushFalloff Falloff = BrushFalloff::Smooth;
		float Spacing = 0.15f;        // between dabs, fraction of the radius

		// Brush specific
		float NoiseScale = 0.08f;     // Noise: features per unit
		float TerraceStep = 2.0f;     // Terrace: height of a step
		float TerraceSharpness = 0.8f;
		float TalusAngle = 35.0f;     // Thermal erosion: steepest slope that holds (degrees)
		int ErosionDrops = 48;        // Hydraulic erosion: drops per dab

		BrushTexture Texture;         // mask of the dabs (none by default)
	};

	// One application of a brush (local space of the terrain)
	struct BrushDab {
		glm::vec2 Center{ 0.0f };     // XZ
		float Pressure = 1.0f;
		bool Invert = false;
		float StrokeHeight = 0.0f;    // height under the cursor when the stroke started (Level)
		float GrabDelta = 0.0f;       // Grab: how far the ground moves up this dab
		uint32_t Seed = 0;            // differs every dab (erosion drops)
	};

	struct BrushInfo {
		BrushType Type;
		const char* Name;
		const char* Description;
		bool Invertible;              // Ctrl does the opposite
		bool FollowsCursor;           // false: the stroke stays where it started (Grab)
	};

	namespace Brushes {

		const std::vector<BrushInfo>& All();
		const BrushInfo& Info(BrushType type);
		const char* FalloffName(BrushFalloff falloff);
		// Weight of a sample at `distance` (fraction of the radius, 0..1)
		float FalloffAt(BrushFalloff falloff, float distance);

		// Applies one dab; returns the samples it changed (already marked dirty in `heights`)
		SampleRect Apply(Heightfield& heights, const BrushSettings& settings, const BrushDab& dab);

	}

}
