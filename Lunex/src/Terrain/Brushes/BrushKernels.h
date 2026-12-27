#pragma once

/**
 * @file BrushKernels.h
 * @brief What each brush does to the heights under one dab (internal to the brushes): the
 * footprint gives every sample inside the radius its weight (falloff x strength x pressure).
 */

#include "TerrainBrush.h"

#include <vector>

namespace Lunex::Terrain::BrushKernels {

	struct Footprint {
		SampleRect Rect;
		int Width = 0;
		std::vector<float> Weights;   // per sample of Rect, row by row (0 outside the radius)

		float At(int x, int z) const { return Weights[static_cast<size_t>(z - Rect.Min.y) * Width + (x - Rect.Min.x)]; }
	};

	Footprint MakeFootprint(const Heightfield& heights, const BrushSettings& settings, const BrushDab& dab);
	// Heights of the rectangle (grown by `border` samples) before the dab, to read neighbours from
	struct Snapshot {
		SampleRect Rect;
		int Width = 0;
		std::vector<float> Heights;
		float At(int x, int z) const { return Heights[static_cast<size_t>(z - Rect.Min.y) * Width + (x - Rect.Min.x)]; }
	};
	Snapshot Capture(const Heightfield& heights, const SampleRect& rect, int border);
	// Box blur of `k` samples each way (separable; the edges average what they have)
	Snapshot Blurred(const Snapshot& before, int k);
	// Blur width for a brush: about a sixth of its radius, in samples
	int BlurWidth(const Heightfield& heights, const BrushSettings& settings);

	// Each returns what it changed
	using Kernel = SampleRect (*)(Heightfield&, const Footprint&, const BrushSettings&, const BrushDab&);

	SampleRect Draw(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Smooth(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Flatten(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Level(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Sharpen(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Noise(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Terrace(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Grab(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect ThermalErosion(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect HydraulicErosion(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	// (SculptBrushes.cpp)
	SampleRect Clay(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Layer(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Crease(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Pinch(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Polish(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Smudge(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Ramp(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Stamp(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);
	SampleRect Restore(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d);

}
