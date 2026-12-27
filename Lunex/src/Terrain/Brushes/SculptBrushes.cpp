#include "stpch.h"
#include "BrushKernels.h"

#include <algorithm>
#include <cmath>

// The brushes that model: clay, layer, crease, pinch, polish, smudge, ramp, stamp, restore

namespace Lunex::Terrain::BrushKernels {

	namespace {
		float Lift(const BrushSettings& s) { return s.Radius * 0.04f * s.Strength; }
		float Sign(const BrushDab& d) { return d.Invert ? -1.0f : 1.0f; }

		template<typename Fn>
		void ForEach(const Footprint& f, Fn&& fn) {
			for (int z = f.Rect.Min.y; z <= f.Rect.Max.y; z++)
				for (int x = f.Rect.Min.x; x <= f.Rect.Max.x; x++) {
					const float w = f.At(x, z);
					if (w > 0.0f) fn(x, z, w);
				}
		}

		// The plane that fits the ground under the brush best (least squares, by the weights)
		struct Plane {
			glm::vec2 At{ 0.0f };
			float Height = 0.0f, SlopeX = 0.0f, SlopeZ = 0.0f;   // per sample
			float operator()(int x, int z) const { return Height + (x - At.x) * SlopeX + (z - At.y) * SlopeZ; }
		};
		bool Fit(const Heightfield& h, const Footprint& f, Plane& plane) {
			double w = 0.0, sx = 0.0, sz = 0.0, sy = 0.0;
			ForEach(f, [&](int x, int z, float weight) { w += weight; sx += weight * x; sz += weight * z; sy += static_cast<double>(weight) * h.At(x, z); });
			if (w <= 1e-6) return false;
			const double mx = sx / w, mz = sz / w, my = sy / w;
			double xx = 0.0, zz = 0.0, xz = 0.0, xy = 0.0, zy = 0.0;
			ForEach(f, [&](int x, int z, float weight) {
				const double dx = x - mx, dz = z - mz, dy = h.At(x, z) - my;
				xx += weight * dx * dx; zz += weight * dz * dz; xz += weight * dx * dz;
				xy += weight * dx * dy; zy += weight * dz * dy;
			});
			plane.At = glm::vec2(static_cast<float>(mx), static_cast<float>(mz));
			plane.Height = static_cast<float>(my);
			const double det = xx * zz - xz * xz;
			if (det > 1e-9) {
				plane.SlopeX = static_cast<float>((xy * zz - zy * xz) / det);
				plane.SlopeZ = static_cast<float>((zy * xx - xy * xz) / det);
			}
			return true;
		}

		// Bilinear height of a snapshot at a point in samples (its edges go on)
		float Sample(const Snapshot& s, float x, float z) {
			x = std::clamp(x, static_cast<float>(s.Rect.Min.x), static_cast<float>(s.Rect.Max.x));
			z = std::clamp(z, static_cast<float>(s.Rect.Min.y), static_cast<float>(s.Rect.Max.y));
			const int x0 = std::clamp(static_cast<int>(x), s.Rect.Min.x, std::max(s.Rect.Max.x - 1, s.Rect.Min.x)), z0 = std::clamp(static_cast<int>(z), s.Rect.Min.y, std::max(s.Rect.Max.y - 1, s.Rect.Min.y));
			const int x1 = std::min(x0 + 1, s.Rect.Max.x), z1 = std::min(z0 + 1, s.Rect.Max.y);
			const float u = x - x0, v = z - z0;
			return (s.At(x0, z0) * (1 - u) + s.At(x1, z0) * u) * (1 - v) + (s.At(x0, z1) * (1 - u) + s.At(x1, z1) * u) * v;
		}

		// The ground is drawn toward the center of the brush (by > 0) or pushed off it
		void Gather(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d, float by) {
			const glm::vec2 center = h.LocalToSample(d.Center);
			const int border = static_cast<int>(s.Radius / h.GetSpacing() * std::abs(by)) + 2;
			const Snapshot before = Capture(h, f.Rect, border);
			ForEach(f, [&](int x, int z, float w) {
				const glm::vec2 p = center + (glm::vec2(x, z) - center) * (1.0f + by * w);
				h.Set(x, z, Sample(before, p.x, p.y));
			});
		}

		bool HasStart(const Heightfield& h, const BrushDab& d) { return d.Start && d.Start->size() == h.GetHeights().size(); }
	}

	SampleRect Clay(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		Plane plane;
		if (!Fit(h, f, plane)) return {};
		// Up to a plane a little over the ground: hollows fill first, what already stands out stays
		const float sign = Sign(d), over = s.Radius * 0.12f * s.Strength;
		ForEach(f, [&](int x, int z, float w) {
			const float now = h.At(x, z), missing = (plane(x, z) - now) * sign + over;
			if (missing > 0.0f) h.Set(x, z, now + sign * std::min(missing * 0.5f, over) * w);
		});
		return f.Rect;
	}

	SampleRect Layer(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		if (!HasStart(h, d) || !d.Cover || d.Cover->size() != d.Start->size()) return {};
		// The same thickness however many times the stroke goes over
		const float thick = s.Height * s.Strength * Sign(d);
		ForEach(f, [&](int x, int z, float w) {
			const size_t i = h.Index(x, z);
			float& cover = (*d.Cover)[i];
			if (w <= cover) return;
			h.Set(x, z, h.At(x, z) + (w - cover) * thick);
			cover = w;
		});
		return f.Rect;
	}

	SampleRect Crease(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		Gather(h, f, s, d, 0.08f * s.Strength);
		const float cut = -Lift(s) * 1.6f * Sign(d);
		ForEach(f, [&](int x, int z, float w) { h.Set(x, z, h.At(x, z) + cut * w * w * w); });
		return f.Rect;
	}

	SampleRect Pinch(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		Gather(h, f, s, d, 0.18f * s.Strength * Sign(d));
		return f.Rect;
	}

	SampleRect Polish(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		Plane plane;
		if (!Fit(h, f, plane)) return {};
		// Only what stands over the plane goes (inverse: only what is under it fills)
		const float sign = Sign(d);
		ForEach(f, [&](int x, int z, float w) {
			const float now = h.At(x, z), over = (now - plane(x, z)) * sign;
			if (over > 0.0f) h.Set(x, z, now - sign * over * std::min(w * s.Strength * 0.6f, 1.0f));
		});
		return f.Rect;
	}

	SampleRect Smudge(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		const glm::vec2 moved = d.Motion / h.GetSpacing();
		if (glm::length(moved) < 1e-4f) return {};
		const Snapshot before = Capture(h, f.Rect, static_cast<int>(glm::length(moved)) + 2);
		ForEach(f, [&](int x, int z, float w) {
			const glm::vec2 p = glm::vec2(x, z) - moved * std::min(w * (0.4f + 0.6f * s.Strength), 1.0f);
			h.Set(x, z, Sample(before, p.x, p.y));
		});
		return f.Rect;
	}

	SampleRect Ramp(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		if (!HasStart(h, d)) return {};
		const glm::vec2 a = h.LocalToSample(d.From), b = h.LocalToSample(d.Center), along = b - a;
		const float length2 = std::max(glm::dot(along, along), 1e-6f);
		ForEach(f, [&](int x, int z, float w) {
			const float t = std::clamp(glm::dot(glm::vec2(x, z) - a, along) / length2, 0.0f, 1.0f);
			const float before = (*d.Start)[h.Index(x, z)];
			h.Set(x, z, before + (glm::mix(d.StrokeHeight, d.EndHeight, t) - before) * std::min(w * s.Strength, 1.0f));
		});
		return f.Rect;
	}

	SampleRect Stamp(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		if (!HasStart(h, d)) return {};
		const float high = s.Height * s.Strength * Sign(d);
		ForEach(f, [&](int x, int z, float w) { h.Set(x, z, (*d.Start)[h.Index(x, z)] + high * w); });
		return f.Rect;
	}

	SampleRect Restore(Heightfield& h, const Footprint& f, const BrushSettings& s, const BrushDab& d) {
		if (!d.Stored || d.Stored->size() != h.GetHeights().size()) return {};
		ForEach(f, [&](int x, int z, float w) {
			const float now = h.At(x, z);
			h.Set(x, z, now + ((*d.Stored)[h.Index(x, z)] - now) * std::min(w * s.Strength * 0.5f, 1.0f));
		});
		return f.Rect;
	}

}
