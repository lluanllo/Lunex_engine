#include "stpch.h"
#include "Spline.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Math {

	namespace {
		constexpr int kSteps = 32;   // of each stretch between two points

		glm::vec3 Finite(const glm::vec3& v) {
			return { std::isfinite(v.x) ? v.x : 0.0f, std::isfinite(v.y) ? v.y : 0.0f, std::isfinite(v.z) ? v.z : 0.0f };
		}
	}

	void Spline::Build(const std::vector<SplinePoint>& points, SplineKind kind, bool closed) {
		m_Samples.clear();
		m_Length = 0.0f;
		const int count = static_cast<int>(points.size());
		m_Closed = closed && count > 2;
		if (count == 0) return;
		m_Samples.push_back({ Finite(points[0].Position), 0.0f });
		if (count == 1) return;

		const auto at = [&](int i) {
			if (m_Closed) return Finite(points[static_cast<size_t>((i + count) % count)].Position);
			// Past the ends of an open one: the end mirrored
			if (i < 0) return 2.0f * Finite(points[0].Position) - Finite(points[1].Position);
			if (i >= count) return 2.0f * Finite(points[static_cast<size_t>(count - 1)].Position) - Finite(points[static_cast<size_t>(count - 2)].Position);
			return Finite(points[static_cast<size_t>(i)].Position);
		};

		const int stretches = m_Closed ? count : count - 1;
		for (int s = 0; s < stretches; s++) {
			// Every kind as a cubic Bezier
			const glm::vec3 a = at(s), d = at(s + 1);
			glm::vec3 b = glm::mix(a, d, 1.0f / 3.0f), c = glm::mix(a, d, 2.0f / 3.0f);
			if (kind == SplineKind::Bezier) {
				b = a + Finite(points[static_cast<size_t>(s)].TangentOut);
				c = d + Finite(points[static_cast<size_t>((s + 1) % count)].TangentIn);
			}
			else if (kind == SplineKind::CatmullRom) {
				// Centripetal: no loops nor cusps where the points are uneven
				const glm::vec3 before = at(s - 1), after = at(s + 2);
				const float d1 = std::sqrt(glm::length(a - before)), d2 = std::sqrt(glm::length(d - a)), d3 = std::sqrt(glm::length(after - d));
				if (d2 > 1e-4f) {
					glm::vec3 m1 = (d - a) / 3.0f, m2 = (d - a) / 3.0f;
					if (d1 > 1e-4f) m1 = ((a - before) / d1 - (d - before) / (d1 + d2) + (d - a) / d2) * (d2 / 3.0f);
					if (d3 > 1e-4f) m2 = ((d - a) / d2 - (after - a) / (d2 + d3) + (after - d) / d3) * (d2 / 3.0f);
					b = a + m1;
					c = d - m2;
				}
			}
			for (int i = 1; i <= kSteps; i++) {
				const float t = static_cast<float>(i) / kSteps, u = 1.0f - t;
				const glm::vec3 p = Finite(u * u * u * a + 3.0f * u * u * t * b + 3.0f * u * t * t * c + t * t * t * d);
				const float step = glm::length(p - m_Samples.back().Position);
				if (!(step > 1e-6f) || !std::isfinite(step)) continue;   // repeated points add nothing
				m_Length += step;
				m_Samples.push_back({ p, m_Length });
			}
		}
	}

	glm::vec3 Spline::PositionAt(float distance) const {
		if (m_Samples.empty()) return glm::vec3(0.0f);
		if (m_Samples.size() == 1 || !(distance > 0.0f)) return m_Samples.front().Position;
		if (distance >= m_Length) return m_Samples.back().Position;
		const auto next = std::upper_bound(m_Samples.begin(), m_Samples.end(), distance, [](float d, const Sample& s) { return d < s.Distance; });
		if (next == m_Samples.end()) return m_Samples.back().Position;
		const Sample &b = *next, &a = *(next - 1);
		return glm::mix(a.Position, b.Position, (distance - a.Distance) / std::max(b.Distance - a.Distance, 1e-6f));
	}

	glm::vec3 Spline::TangentAt(float distance) const {
		const glm::vec3 none(0.0f, 0.0f, 1.0f);
		if (m_Samples.size() < 2) return none;
		const float d = distance > 0.0f ? std::min(distance, m_Length) : 0.0f;
		auto next = std::upper_bound(m_Samples.begin(), m_Samples.end(), d, [](float v, const Sample& s) { return v < s.Distance; });
		if (next == m_Samples.end()) next = m_Samples.end() - 1;
		if (next == m_Samples.begin()) ++next;
		const glm::vec3 t = next->Position - (next - 1)->Position;
		const float length = glm::length(t);
		return length > 1e-6f ? t / length : none;
	}

	float Spline::Closest(const glm::vec3& point) const {
		const glm::vec3 p = Finite(point);
		float best = 1e30f, at = 0.0f;
		for (size_t i = 0; i + 1 < m_Samples.size(); i++) {
			const Sample &a = m_Samples[i], &b = m_Samples[i + 1];
			const glm::vec3 ab = b.Position - a.Position;
			const float t = std::clamp(glm::dot(p - a.Position, ab) / std::max(glm::dot(ab, ab), 1e-12f), 0.0f, 1.0f);
			const glm::vec3 off = p - (a.Position + ab * t);
			const float distance = glm::dot(off, off);
			if (distance < best) { best = distance; at = a.Distance + (b.Distance - a.Distance) * t; }
		}
		return at;
	}

}
