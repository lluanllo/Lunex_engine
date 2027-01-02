#pragma once

/**
 * @file Crown.h
 * @brief The shape a crown is kept in. A tree is not the sum of its branches: light, wind and cattle trim it into a
 * dome, a cone or an umbrella. Set on a stem of the ground, for everything that grows on it
 */

#include "Nature/Chance.h"
#include "Nature/Recipe.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::Nature {

	struct Crown {
		CrownShape Shape = CrownShape::None;
		glm::vec3 Foot{ 0.0f };          // of its axis, at its lowest height
		float Half = 1.0f, Height = 1.0f, Fill = 1.0f, Rough = 0.0f;
		uint32_t Seed = 0;
		float Middle = 0.5f;             // the height (0..1) everything of it is seen from
		std::array<float, 65> Edge{};    // how away it goes from there, from straight down to straight up

		// Half of its width at a height, both 0..1. Under the ground of an umbrella there is nothing
		bool Holds(float r, float v) const {
			if (v < 0.0f || v > 1.0f) return false;
			const auto arch = [](float x) { return std::sqrt(std::max(0.0f, 1.0f - x * x)); };
			switch (Shape) {
				case CrownShape::Dome: return r <= (v < 0.28f ? std::sqrt(1.0f - 0.45f * std::pow((0.28f - v) / 0.28f, 2.0f)) : arch((v - 0.28f) / 0.72f));
				case CrownShape::Sphere: return r <= arch(2.0f * v - 1.0f);
				case CrownShape::Cone: return r <= (1.0f - v) * std::min(1.0f, 0.6f + v * 5.0f);
				case CrownShape::Column: return r <= arch(std::max(0.0f, std::abs(2.0f * v - 1.0f) - 0.7f) / 0.3f);
				case CrownShape::Vase: return r <= (0.4f + 0.6f * std::min(1.0f, v / 0.8f)) * arch(std::max(0.0f, v - 0.8f) / 0.2f);
				case CrownShape::Umbrella: return r <= arch(v) && v >= 0.45f * (1.0f - r * r);
				default: return true;
			}
		}

		static Crown Of(const Part& root, const glm::vec3& at, float size, uint32_t seed) {
			Crown c;
			c.Shape = root.As<CrownShape>(P::Crown);
			if (c.Shape == CrownShape::None) return c;
			c.Half = std::max(root.Get(P::CrownWidth) * 0.5f, 0.01f) * size;
			c.Height = std::max(root.Get(P::CrownHeight), 0.01f) * size;
			c.Foot = { at.x, root.Get(P::CrownBase) * size, at.z };
			c.Fill = root.Get(P::CrownFill);
			c.Rough = root.Get(P::CrownRough);
			c.Seed = seed;
			c.Middle = c.Shape == CrownShape::Dome ? 0.35f : c.Shape == CrownShape::Cone ? 0.3f : c.Shape == CrownShape::Vase ? 0.6f : c.Shape == CrownShape::Umbrella ? 0.7f : 0.5f;
			for (size_t i = 0; i < c.Edge.size(); i++) {
				const float angle = glm::pi<float>() * (static_cast<float>(i) / (c.Edge.size() - 1) - 0.5f);
				const float r = std::cos(angle), v = std::sin(angle);
				float in = 0.0f, out = 3.0f;
				for (int step = 0; step < 24; step++) {
					const float mid = (in + out) * 0.5f;
					(c.Holds(r * mid, c.Middle + v * mid) ? in : out) = mid;
				}
				c.Edge[i] = std::max(in, 0.01f);
			}
			return c;
		}

		explicit operator bool() const { return Shape != CrownShape::None; }

		// Where a point is between its middle (0) and its edge (1); more is outside
		float Reach(const glm::vec3& p) const {
			const glm::vec3 q((p.x - Foot.x) / Half, (p.y - Foot.y) / Height - Middle, (p.z - Foot.z) / Half);
			const float away = glm::length(q);
			if (away < 1e-5f) return 0.0f;
			const glm::vec3 way = q / away;
			const float at = (std::asin(glm::clamp(way.y, -1.0f, 1.0f)) / glm::pi<float>() + 0.5f) * (Edge.size() - 1);
			const size_t i = std::min(static_cast<size_t>(at), Edge.size() - 2);
			float edge = glm::mix(Edge[i], Edge[i + 1], at - i);
			if (Rough > 0.0f) edge *= 1.0f + Rough * (0.3f * Noise(way * 2.6f, Seed) + 0.16f * Noise(way * 6.5f, Seed + 1u));
			return away / edge;
		}
		// Out of it from its middle
		glm::vec3 Outward(const glm::vec3& p) const {
			const glm::vec3 q((p.x - Foot.x) / (Half * Half), (p.y - Foot.y - Middle * Height) / (Height * Height), (p.z - Foot.z) / (Half * Half));
			const float away = glm::length(q);
			return away > 1e-6f ? q / away : glm::vec3(0, 1, 0);
		}
		// For wood: what is under it is the trunk and what carries it, allowed unless it goes down from where it began
		float ReachOfWood(glm::vec3 p, float born) const {
			if (p.y >= born - 0.02f) p.y = std::max(p.y, Foot.y + Middle * Height);
			return Reach(p);
		}
	};

}
