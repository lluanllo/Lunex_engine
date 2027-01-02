#include "stpch.h"
#include "HairWeave.h"
#include "Parts/Pieces.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Nature {

	Rail::Rail(const std::vector<glm::vec3>& line, const glm::vec3& side) {
		const int many = static_cast<int>(line.size());
		if (many < 2) return;
		Points.resize(many);
		for (int i = 0; i < many; i++) {
			Point& p = Points[i];
			p.At = line[i];
			p.Along = Unit(line[std::min(i + 1, many - 1)] - line[std::max(i - 1, 0)], i ? Points[i - 1].Along : glm::vec3(0, 1, 0));
			p.Distance = i ? Points[i - 1].Distance + glm::distance(line[i], line[i - 1]) : 0.0f;
			const glm::vec3 from = i ? Points[i - 1].Side : glm::dot(side, side) > 1e-10f ? side : Across(p.Along);
			p.Side = Unit(from - p.Along * glm::dot(from, p.Along), Across(p.Along));
			p.Up = glm::cross(p.Along, p.Side);
		}
	}

	Rail::Point Rail::At(float distance) const {
		if (Points.empty()) return {};
		const auto next = std::lower_bound(Points.begin(), Points.end(), distance, [](const Point& p, float d) { return p.Distance < d; });
		if (next == Points.begin()) return Points.front();
		if (next == Points.end()) return Points.back();
		const Point &a = *(next - 1), &b = *next;
		const float t = (distance - a.Distance) / std::max(b.Distance - a.Distance, 1e-9f);
		Point out;
		out.At = glm::mix(a.At, b.At, t);
		out.Along = Unit(glm::mix(a.Along, b.Along, t), a.Along);
		out.Side = Unit(glm::mix(a.Side, b.Side, t), a.Side);
		out.Up = glm::cross(out.Along, out.Side);
		out.Distance = distance;
		return out;
	}

	Rail TailOf(const HairTie& tie) {
		constexpr int kSteps = 48;
		std::vector<glm::vec3> line;
		if (tie.Is == Weave::Bun) {
			// Around where it is tied, each turn on the last one, and its end inside
			const glm::vec3 side = Across(tie.Out), up = glm::cross(tie.Out, side);
			const float turns = std::max(tie.Turns, 1.0f);
			for (int i = 0; i <= kSteps * 2; i++) {
				const float t = static_cast<float>(i) / (kSteps * 2), a = t * turns * kTau;
				const float round = tie.Width * glm::mix(0.35f, 1.0f, std::sin(std::min(t * 1.25f, 1.0f) * kPi * 0.5f)) * (t > 0.8f ? glm::mix(1.0f, 0.5f, (t - 0.8f) / 0.2f) : 1.0f);
				line.push_back(tie.Point + tie.Out * (tie.Width * (0.35f + 0.55f * t)) + (side * std::cos(a) + up * std::sin(a)) * (round * 0.6f));
			}
			return Rail(line, tie.Out);
		}
		// Through its three points
		const glm::vec3 p[4] = { tie.Point, tie.Point + tie.Path[0], tie.Point + tie.Path[1], tie.Point + tie.Path[2] };
		const glm::vec3 before = p[0] - Unit(tie.Out) * glm::length(tie.Path[0]), after = p[3] * 2.0f - p[2];
		const auto at = [&](int i) { return i < 0 ? before : i > 3 ? after : p[i]; };
		for (int i = 0; i <= kSteps; i++) {
			const float t = static_cast<float>(i) / kSteps * 3.0f;
			const int k = std::min(static_cast<int>(t), 2);
			const float u = t - k;
			const glm::vec3 a = at(k - 1), b = at(k), c = at(k + 1), d = at(k + 2);
			line.push_back(0.5f * (2.0f * b + (c - a) * u + (2.0f * a - 5.0f * b + 4.0f * c - d) * (u * u) + (3.0f * b - a - 3.0f * c + d) * (u * u * u)));
		}
		return Rail(line);
	}

	glm::vec2 WovenAt(const Woven& of, uint64_t hair, float t) {
		enum : uint32_t { Turn = 6100, Out, Which, Wild };
		const float belly = glm::clamp(of.Belly, 0.05f, 0.95f);
		const float width = of.Width * (t < belly ? glm::mix(of.Neck, 1.0f, Smooth(0.0f, belly, t)) : glm::mix(1.0f, of.Tip, Smooth(belly, 1.0f, t)));
		const float a = Chance(hair, Turn) * kTau, r = std::sqrt(Chance(hair, Out));
		const auto disc = [](float angle, float radius) { return glm::vec2(std::cos(angle), std::sin(angle)) * radius; };
		glm::vec2 at;
		switch (of.Is) {
			case Weave::Braid: {
				// Three strands, each one over the next: a flat eight
				const int which = std::min(static_cast<int>(Chance(hair, Which) * 3.0f), 2);
				const float phase = t * of.Turns * kPi + which * kTau / 3.0f;
				at = glm::vec2(std::sin(phase) * 0.58f, std::sin(phase * 2.0f) * 0.3f) + disc(a + phase * 0.5f, r * 0.4f);
				break;
			}
			case Weave::Twist: {
				const int which = Chance(hair, Which) < 0.5f ? 0 : 1;
				const float phase = t * of.Turns * kTau + which * kPi;
				at = disc(phase, 0.48f) + disc(a + phase, r * 0.52f);
				break;
			}
			case Weave::Dreadlock: {
				// What is seen is its outside, and none is even
				const float lump = 0.85f + 0.3f * Noise({ t * 9.0f, Chance(hair, Which) * 1.5f, 3.3f }, 77u);
				at = disc(a + t * of.Turns * kTau, std::pow(r, 0.4f) * lump);
				break;
			}
			default: at = disc(a, r); break;
		}
		if (of.Fuzz > 0.0f) {
			const uint32_t wild = static_cast<uint32_t>(hair);
			const float times = of.Is == Weave::Dreadlock ? 14.0f : 4.0f, out = of.Fuzz * (0.3f + 1.2f * std::pow(Chance(hair, Wild), 3.0f));
			at += glm::vec2(Noise({ t * times, 0.5f, 0.0f }, wild), Noise({ t * times, 9.5f, 0.0f }, wild)) * out;
		}
		return at * width;
	}

	int StepsOf(const Woven& of) {
		switch (of.Is) {
			case Weave::Braid: return static_cast<int>(std::ceil(of.Turns * 4.0f));
			case Weave::Twist: return static_cast<int>(std::ceil(of.Turns * 7.0f));
			case Weave::Dreadlock: return std::max(static_cast<int>(std::ceil(of.Turns * 5.0f)), 14);
			case Weave::Bun: return 40;
			default: return 1;
		}
	}

}
