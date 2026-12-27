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
		Clay,              // fills up to a plane a little over the ground
		Layer,             // the same thickness however often a stroke goes over
		Crease,            // a narrow cut that draws its sides together
		Pinch,             // draws the ground toward the middle
		Polish,            // takes off what stands over the plane of the ground
		Smudge,            // drags the ground along
		Ramp,              // an even slope from where the stroke starts to where it ends
		Stamp,             // the texture once, as large as it is dragged
		Restore,           // back to a stored shape
		Mask,              // protects the ground from the others
		Count
	};

	// How a brush follows the mouse
	enum class StrokeKind : uint8_t {
		Path = 0,          // a dab every so often along the way
		Lift,              // stays where it began and goes up and down (Grab)
		Line,              // from where it began to where the mouse is (Ramp)
		Stamp,             // once, its size is how far it is dragged
	};
	// The palette of the editor shows them together
	enum class BrushGroup : uint8_t { Sculpt = 0, Surface, Shape, Erosion, Mask, Count };

	enum class BrushFalloff : uint8_t { Smooth = 0, Sphere, Root, Sharp, Linear, Constant, Count };

	struct BrushSettings {
		BrushType Type = BrushType::Draw;
		float Radius = 8.0f;          // world units
		float Strength = 0.5f;        // 0..1
		BrushFalloff Falloff = BrushFalloff::Smooth;
		float Hardness = 0.0f;        // fraction of the radius with the full effect, before the falloff begins
		float Spacing = 0.15f;        // between dabs, fraction of the radius

		// Brush specific
		float Height = 2.0f;          // Layer: its thickness, Stamp: how high its white is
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
		bool Everywhere = false;      // the whole terrain, not a circle
		float StrokeHeight = 0.0f;    // height under the cursor when the stroke started (Level, Ramp)
		float EndHeight = 0.0f;       // Ramp: height where it ends
		glm::vec2 From{ 0.0f };       // Ramp: where it starts
		glm::vec2 Motion{ 0.0f };     // Smudge: how far the brush went since the last dab
		float GrabDelta = 0.0f;       // Grab: how far the ground moves up this dab
		uint32_t Seed = 0;            // differs every dab (erosion drops)

		// One value per height, all of them optional
		const std::vector<float>* Mask = nullptr;     // 1 where nothing may change
		const std::vector<float>* Start = nullptr;    // the heights when the stroke started (Layer, Ramp, Stamp)
		const std::vector<float>* Stored = nullptr;   // the shape Restore goes back to
		std::vector<float>* Cover = nullptr;          // Layer: how much of it each height has already
	};

	struct BrushInfo {
		BrushType Type;
		const char* Name;
		const char* Description;
		BrushGroup Group;
		bool Invertible;              // can do the opposite
		StrokeKind Stroke;
		bool KeepsWorking;            // also while the mouse holds still
	};

	namespace Brushes {

		const std::vector<BrushInfo>& All();
		const BrushInfo& Info(BrushType type);
		const char* FalloffName(BrushFalloff falloff);
		const char* GroupName(BrushGroup group);
		// Weight of a sample at `distance` (fraction of the radius, 0..1)
		float FalloffAt(BrushFalloff falloff, float distance);

		// Applies one dab; returns the samples it changed (already marked dirty in `heights`)
		SampleRect Apply(Heightfield& heights, const BrushSettings& settings, const BrushDab& dab);
		// The Mask brush: protects (inverse: frees) the samples under one dab
		SampleRect PaintMask(const Heightfield& heights, std::vector<float>& mask, const BrushSettings& settings, const BrushDab& dab);

		// Ready-made brushes: a kind with its settings and its texture
		struct BrushPreset { const char* Name; const char* Description; BrushSettings Settings; };
		const std::vector<BrushPreset>& Presets();

	}

}
