#include "stpch.h"
#include "WaterBed.h"

#include "Physics/Water/WaterShape.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex::Terrain {

	SampleRect DigWaterBed(Heightfield& heights, const glm::mat4& place, const WaterShape& water, float depth) {
		SampleRect changed;
		if (water.Empty() || depth <= 0.0f || std::abs(glm::determinant(glm::mat3(place))) < 1e-9f) return changed;
		constexpr float kCut = 0.7f, kFill = 0.5f;   // how steep the banks are, dug and raised
		const auto& rows = water.Rows();
		const float half = water.Size().x * 0.5f;
		const float slope = std::min(half, std::max(depth * 1.6f, 0.3f)), above = std::min(0.12f + 0.05f * depth, 0.4f);
		const glm::mat4 toLocal = glm::inverse(place);

		// The samples it can reach: the banks end where they meet the ground
		glm::vec3 lo, hi;
		water.Bounds(lo, hi);
		const glm::vec2 range = heights.GetHeightRange();
		float reach = 0.0f;
		for (const float y : { range.x, range.y }) {
			const float ground = glm::vec3(place * glm::vec4(0.0f, y, 0.0f, 1.0f)).y;
			reach = std::max({ reach, (ground - lo.y) / kCut, (hi.y - ground) / kFill });
		}
		reach = std::min(reach + 1.0f, 60.0f);
		glm::vec2 from(std::numeric_limits<float>::max()), to(-from);
		for (int k = 0; k < 8; k++) {
			const glm::vec3 corner((k & 1) ? hi.x + reach : lo.x - reach, (k & 2) ? hi.y : lo.y, (k & 4) ? hi.z + reach : lo.z - reach);
			const glm::vec3 l = toLocal * glm::vec4(corner, 1.0f);
			const glm::vec2 s = heights.LocalToSample({ l.x, l.z });
			from = glm::min(from, s);
			to = glm::max(to, s);
		}
		const int last = static_cast<int>(heights.GetResolution()) - 1;
		const glm::ivec2 first = glm::max(glm::ivec2(glm::floor(from)), glm::ivec2(0)), end = glm::min(glm::ivec2(glm::ceil(to)), glm::ivec2(last));

		for (int z = first.y; z <= end.y; z++)
			for (int x = first.x; x <= end.x; x++) {
				const glm::vec2 xz = heights.SampleToLocal(static_cast<float>(x), static_cast<float>(z));
				const float was = heights.At(x, z);
				const glm::vec3 p = place * glm::vec4(xz.x, was, xz.y, 1.0f);
				// The nearest place of its middle line
				float nearest = std::numeric_limits<float>::max(), surface = 0.0f, side = 0.0f, start = 0.0f;
				for (size_t i = 0; i + 1 < rows.size(); i++) {
					const glm::vec2 a(rows[i].Center.x, rows[i].Center.z), b(rows[i + 1].Center.x, rows[i + 1].Center.z), d = b - a, q(p.x - a.x, p.z - a.y);
					const float length2 = std::max(glm::dot(d, d), 1e-12f), free = glm::dot(q, d) / length2, t = std::clamp(free, 0.0f, 1.0f);
					const glm::vec2 off = q - d * t;
					const float far2 = glm::dot(off, off);
					if (far2 >= nearest) continue;
					nearest = far2;
					surface = glm::mix(rows[i].Center.y, rows[i + 1].Center.y, t);
					const float length = std::sqrt(length2);
					side = std::abs(q.x * d.y - q.y * d.x) / length;
					// (beyond an end: how far; inside of a lake: how near the end is)
					const float before = (static_cast<float>(i) + free) * water.Cell().y;
					start = std::min(before, water.Size().y - before);
				}
				// Metres from its edge: negative out of it
				float edge = half - side;
				if (!water.IsRiver() || start < 0.0f) edge = edge < 0.0f && start < 0.0f ? -std::hypot(edge, start) : std::min(edge, start);
				float target = p.y;
				if (edge > 0.0f) target = surface + above - (above + depth) * glm::smoothstep(0.0f, slope, edge);
				else target = std::clamp(p.y, surface + above + edge * kFill, surface + above - edge * kCut);
				if (std::abs(target - p.y) < 1e-4f || -edge > reach) continue;
				const float height = (toLocal * glm::vec4(p.x, target, p.z, 1.0f)).y;
				if (!std::isfinite(height)) continue;
				heights.Set(x, z, height);
				SampleRect one;
				one.Min = one.Max = { x, z };
				changed.Include(one);
			}
		if (!changed.IsEmpty()) heights.MarkDirty(changed);
		return changed;
	}

}
