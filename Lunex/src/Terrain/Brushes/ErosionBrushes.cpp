#include "stpch.h"
#include "BrushKernels.h"

#include "Graph/Procedural.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Terrain::BrushKernels {

	namespace {
		constexpr int kThermalPasses = 3;

		// Hydraulic erosion of drops (Hans Theobald Beyer, "Implementation of a method for hydraulic
		// erosion", 2015), in sample units
		constexpr float kInertia = 0.05f;
		constexpr float kCapacity = 4.0f;
		constexpr float kMinSlope = 0.01f;
		constexpr float kDeposit = 0.3f;
		constexpr float kErode = 0.3f;
		constexpr float kEvaporate = 0.02f;
		constexpr float kGravity = 4.0f;
		constexpr int kDropSteps = 40;

		struct Gradient { float Height; glm::vec2 Slope; };

		Gradient GradientAt(const Heightfield& h, const glm::vec2& p) {
			const int x = static_cast<int>(p.x), z = static_cast<int>(p.y);
			const float u = p.x - x, v = p.y - z;
			const float a = h.At(x, z), b = h.At(x + 1, z), c = h.At(x, z + 1), d = h.At(x + 1, z + 1);
			return { a * (1 - u) * (1 - v) + b * u * (1 - v) + c * (1 - u) * v + d * u * v,
				glm::vec2((b - a) * (1 - v) + (d - c) * v, (c - a) * (1 - u) + (d - b) * u) };
		}

		// Adds `amount` at a point, shared bilinearly by the four samples around it
		void Spread(Heightfield& h, const glm::vec2& p, float amount) {
			const int x = static_cast<int>(p.x), z = static_cast<int>(p.y);
			const float u = p.x - x, v = p.y - z;
			h.Set(x, z, h.At(x, z) + amount * (1 - u) * (1 - v));
			h.Set(x + 1, z, h.At(x + 1, z) + amount * u * (1 - v));
			h.Set(x, z + 1, h.At(x, z + 1) + amount * (1 - u) * v);
			h.Set(x + 1, z + 1, h.At(x + 1, z + 1) + amount * u * v);
		}

		float Random(uint32_t seed, int i, int k) { return Graph::Procedural::Hash01(static_cast<int>(seed), i, k); }
	}

	SampleRect ThermalErosion(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab&) {
		// What a slope can hold between two neighbouring samples
		const float talus = std::tan(glm::radians(std::clamp(s.TalusAngle, 1.0f, 89.0f))) * h.GetSpacing();
		const int res = static_cast<int>(h.GetResolution());
		const SampleRect changed = f.Rect.Grown(1, res);
		for (int pass = 0; pass < kThermalPasses; pass++) {
			const Snapshot before = Capture(h, f.Rect, 1);
			for (int z = f.Rect.Min.y; z <= f.Rect.Max.y; z++)
				for (int x = f.Rect.Min.x; x <= f.Rect.Max.x; x++) {
					const float w = f.At(x, z) * s.Strength;
					if (w <= 0.0f) continue;
					const float here = before.At(x, z);
					// The steepest drop to a neighbour, and how much of it is over the talus
					float steepest = 0.0f;
					glm::ivec2 lowest(x, z);
					for (int dz = -1; dz <= 1; dz++)
						for (int dx = -1; dx <= 1; dx++) {
							const int nx = x + dx, nz = z + dz;
							if ((dx == 0 && dz == 0) || !h.Contains(nx, nz)) continue;
							const float drop = (here - before.At(nx, nz)) / ((dx != 0 && dz != 0) ? 1.41421356f : 1.0f);
							if (drop > steepest) { steepest = drop; lowest = { nx, nz }; }
						}
					if (steepest <= talus) continue;
					const float moved = (steepest - talus) * 0.5f * std::min(w, 1.0f);
					h.Set(x, z, h.At(x, z) - moved);
					h.Set(lowest.x, lowest.y, h.At(lowest.x, lowest.y) + moved);
				}
		}
		return changed;
	}

	SampleRect HydraulicErosion(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		const int res = static_cast<int>(h.GetResolution());
		const float limit = static_cast<float>(res - 2) + 0.999f;
		const glm::vec2 center = glm::vec2(f.Rect.Min + f.Rect.Max) * 0.5f;
		const glm::vec2 halfSize = glm::vec2(f.Rect.Max - f.Rect.Min) * 0.5f;
		SampleRect changed;

		for (int drop = 0; drop < std::max(s.ErosionDrops, 1); drop++) {
			// A random point of the brush's disc
			const float angle = Random(d.Seed, drop, 0) * 6.2831853f, radius = std::sqrt(Random(d.Seed, drop, 1));
			glm::vec2 p = center + glm::vec2(std::cos(angle), std::sin(angle)) * halfSize * radius;
			if (d.Everywhere) p = glm::vec2(f.Rect.Min) + glm::vec2(Random(d.Seed, drop, 0), Random(d.Seed, drop, 1)) * halfSize * 2.0f;
			glm::vec2 dir(0.0f);
			float speed = 1.0f, water = 1.0f, sediment = 0.0f;

			for (int step = 0; step < kDropSteps; step++) {
				if (p.x < 0.0f || p.y < 0.0f || p.x > limit || p.y > limit) break;
				const glm::ivec2 cell(p);
				if (!(cell.x >= f.Rect.Min.x && cell.y >= f.Rect.Min.y && cell.x <= f.Rect.Max.x && cell.y <= f.Rect.Max.y)) break;
				const float weight = f.At(cell.x, cell.y) * s.Strength;
				if (weight <= 0.0f) break;

				const Gradient g = GradientAt(h, p);
				dir = dir * kInertia - g.Slope * (1.0f - kInertia);
				const float length = glm::length(dir);
				if (length < 1e-6f) break;
				dir /= length;
				const glm::vec2 next = p + dir;
				if (next.x < 0.0f || next.y < 0.0f || next.x > limit || next.y > limit) break;

				const float dh = GradientAt(h, next).Height - g.Height;
				const float capacity = std::max(-dh, kMinSlope) * speed * water * kCapacity;
				changed.Include({ glm::ivec2(p), glm::ivec2(p) + 1 });
				if (sediment > capacity || dh > 0.0f) {
					// Uphill: fill the pit behind; else drop what it cannot carry
					const float amount = dh > 0.0f ? std::min(dh, sediment) : (sediment - capacity) * kDeposit;
					sediment -= amount;
					Spread(h, p, amount * weight);
				}
				else {
					const float amount = std::min((capacity - sediment) * kErode, -dh);
					sediment += amount;
					Spread(h, p, -amount * weight);
				}
				speed = std::sqrt(std::max(speed * speed + dh * kGravity * -1.0f, 0.0f));
				water *= 1.0f - kEvaporate;
				p = next;
			}
		}
		return changed;
	}

}
