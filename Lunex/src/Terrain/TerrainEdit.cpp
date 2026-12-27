#include "stpch.h"
#include "TerrainEdit.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Terrain {

	namespace {
		constexpr float kRim = 1.45f;   // times the radius that a hole reaches with what came out of it

		// Of a hole, -1 in the middle. What is thrown out lies around it, less than what it leaves
		float Crater(float d) {
			const float bowl = d < 1.0f ? -(1.0f - d * d) * (1.0f - 0.35f * d * d) : 0.0f;
			const float rim = (d - 1.02f) / (d < 1.02f ? 0.16f : 0.26f);
			const float end = std::clamp((kRim - d) / 0.3f, 0.0f, 1.0f);
			return bowl + 0.2f * std::exp(-rim * rim) * end;
		}

		// How much farther than its radius a hole reaches in a direction: no two are the same, and none is a circle
		float Uneven(const glm::vec2& from, const glm::vec2& at) {
			const float a = std::atan2(from.y, from.x), k = at.x * 1.7f + at.y * 2.3f;
			return 1.0f + 0.05f * std::sin(3.0f * a + k) + 0.035f * std::sin(5.0f * a + 2.1f * k) + 0.02f * std::sin(11.0f * a + 3.7f * k);
		}
	}

	bool ApplyEdit(Heightfield& heights, const TerrainEdit& edit) {
		if (!(edit.Radius > 0.0f) || !std::isfinite(edit.Radius) || !std::isfinite(edit.Amount) || !std::isfinite(edit.At.x) || !std::isfinite(edit.At.y)) return false;
		const bool hole = edit.What == TerrainEdit::Kind::Dig && edit.Amount > 0.0f;
		const float reach = edit.Radius * (hole ? kRim * 1.11f : 1.0f);
		const int last = static_cast<int>(heights.GetResolution()) - 1;
		const glm::vec2 a = heights.LocalToSample(edit.At - glm::vec2(reach)), b = heights.LocalToSample(edit.At + glm::vec2(reach));
		const glm::ivec2 lo = glm::max(glm::ivec2(glm::ceil(glm::min(a, b))), glm::ivec2(0)), hi = glm::min(glm::ivec2(glm::floor(glm::max(a, b))), glm::ivec2(last));
		if (lo.x > hi.x || lo.y > hi.y) return false;

		// (Smooth reads the neighbours as they were)
		std::vector<float> before;
		const int width = hi.x - lo.x + 3;
		const auto old = [&](int x, int z) { return before[static_cast<size_t>(z - lo.y + 1) * width + (x - lo.x + 1)]; };
		if (edit.What == TerrainEdit::Kind::Smooth) {
			before.reserve(static_cast<size_t>(width) * (hi.y - lo.y + 3));
			for (int z = lo.y - 1; z <= hi.y + 1; z++)
				for (int x = lo.x - 1; x <= hi.x + 1; x++) before.push_back(heights.At(std::clamp(x, 0, last), std::clamp(z, 0, last)));
		}
		for (int z = lo.y; z <= hi.y; z++)
			for (int x = lo.x; x <= hi.x; x++) {
				const glm::vec2 from = heights.SampleToLocal(static_cast<float>(x), static_cast<float>(z)) - edit.At;
				const float d = glm::length(from) / (edit.Radius * (hole ? Uneven(from, edit.At) : 1.0f));
				if (d >= (hole ? kRim : 1.0f)) continue;
				const float h = heights.At(x, z), inside = std::max(1.0f - d * d, 0.0f), weight = inside * inside;
				switch (edit.What) {
					case TerrainEdit::Kind::Dig: heights.Set(x, z, h + (hole ? edit.Amount * Crater(d) : -edit.Amount * weight)); break;
					case TerrainEdit::Kind::Smooth: {
						const float around = (old(x - 1, z) + old(x + 1, z) + old(x, z - 1) + old(x, z + 1)) * 0.25f;
						heights.Set(x, z, glm::mix(h, around, std::clamp(edit.Amount, 0.0f, 1.0f) * weight));
						break;
					}
					case TerrainEdit::Kind::Level: heights.Set(x, z, glm::mix(h, edit.Amount, glm::smoothstep(0.0f, 0.35f, 1.0f - d))); break;
				}
			}
		heights.MarkDirty({ lo, hi });
		return true;
	}

}
