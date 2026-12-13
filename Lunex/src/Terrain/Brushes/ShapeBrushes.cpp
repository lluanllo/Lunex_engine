#include "stpch.h"
#include "BrushKernels.h"

#include "Graph/Procedural.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Terrain::BrushKernels {

	namespace {
		// How far one full-strength dab moves the ground, for brushes that add height
		float Lift(const BrushSettings& s) { return s.Radius * 0.04f * s.Strength; }
		float Sign(const BrushDab& d) { return d.Invert ? -1.0f : 1.0f; }

		// Calls fn(x, z, weight) for every sample of the footprint with some weight
		template<typename Fn>
		void ForEach(const Footprint& f, Fn&& fn) {
			for (int z = f.Rect.Min.y; z <= f.Rect.Max.y; z++)
				for (int x = f.Rect.Min.x; x <= f.Rect.Max.x; x++) {
					const float w = f.At(x, z);
					if (w > 0.0f) fn(x, z, w);
				}
		}

		// Every sample moves towards its own target by `rate` x weight x strength
		template<typename Target>
		SampleRect Towards(Heightfield& h, const Footprint& f, const BrushSettings& s, float rate, Target&& target) {
			ForEach(f, [&](int x, int z, float w) {
				const float now = h.At(x, z);
				h.Set(x, z, now + (target(x, z, now) - now) * std::min(w * s.Strength * rate, 1.0f));
			});
			return f.Rect;
		}
	}

	SampleRect Draw(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		const float lift = Lift(s) * Sign(d);
		ForEach(f, [&](int x, int z, float w) { h.Set(x, z, h.At(x, z) + lift * w); });
		return f.Rect;
	}

	SampleRect Smooth(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab&) {
		const int k = BlurWidth(h, s);
		const Snapshot blurred = Blurred(Capture(h, f.Rect, k), k);
		return Towards(h, f, s, 1.0f, [&](int x, int z, float) { return blurred.At(x, z); });
	}

	SampleRect Flatten(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		double sum = 0.0, weights = 0.0;
		ForEach(f, [&](int x, int z, float w) { sum += static_cast<double>(h.At(x, z)) * w; weights += w; });
		if (weights <= 0.0) return {};
		const float mean = static_cast<float>(sum / weights);
		if (d.Invert) {
			// Contrast: away from the mean
			ForEach(f, [&](int x, int z, float w) { const float now = h.At(x, z); h.Set(x, z, now + (now - mean) * w * s.Strength * 0.1f); });
			return f.Rect;
		}
		return Towards(h, f, s, 0.5f, [&](int, int, float) { return mean; });
	}

	SampleRect Level(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		return Towards(h, f, s, 0.5f, [&](int, int, float) { return d.StrokeHeight; });
	}

	SampleRect Sharpen(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		if (d.Invert) return Smooth(h, f, s, d);
		const int k = BlurWidth(h, s);
		const Snapshot blurred = Blurred(Capture(h, f.Rect, k), k);
		ForEach(f, [&](int x, int z, float w) {
			const float now = h.At(x, z);
			h.Set(x, z, now + (now - blurred.At(x, z)) * w * s.Strength * 0.5f);
		});
		return f.Rect;
	}

	SampleRect Noise(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		// The same pattern wherever the brush goes: strokes grow its features instead of blurring them
		const float lift = Lift(s) * Sign(d);
		const float scale = std::max(s.NoiseScale, 1e-4f);
		ForEach(f, [&](int x, int z, float w) {
			const glm::vec2 p = h.SampleToLocal(static_cast<float>(x), static_cast<float>(z)) * scale;
			const float n = Graph::Procedural::Fbm(glm::vec3(p.x, 0.37f, p.y), 4.0f, 0.5f, 2.0f) * 2.0f - 1.0f;
			h.Set(x, z, h.At(x, z) + lift * n * w);
		});
		return f.Rect;
	}

	SampleRect Terrace(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab&) {
		const float step = std::max(s.TerraceStep, 1e-3f);
		// Risers take this fraction of each step; the rest is flat
		const float riser = std::clamp(1.0f - s.TerraceSharpness * 0.95f, 0.05f, 1.0f);
		return Towards(h, f, s, 0.5f, [&](int, int, float now) {
			const float k = now / step, base = std::floor(k), t = k - base;
			const float u = std::clamp((t - (1.0f - riser)) / riser, 0.0f, 1.0f);
			return (base + u * u * (3.0f - 2.0f * u)) * step;
		});
	}

	SampleRect Grab(Heightfield& h, const Footprint& f, const BrushSettings&, const BrushDab& d) {
		if (d.GrabDelta == 0.0f) return {};
		ForEach(f, [&](int x, int z, float w) { h.Set(x, z, h.At(x, z) + d.GrabDelta * w); });
		return f.Rect;
	}

}
