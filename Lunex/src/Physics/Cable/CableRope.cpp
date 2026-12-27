#include "stpch.h"
#include "CableRope.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kMaxSpeed = 60.0f;   // m/s

		glm::vec3 Sideways(const glm::vec3& way) {
			const glm::vec3 other = std::abs(way.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
			return glm::normalize(glm::cross(way, other));
		}
	}

	std::vector<glm::vec3> CableRope::Hang(const glm::vec3& from, const glm::vec3& to, float length, int count, const glm::vec3& up) {
		count = std::max(count, 1);
		std::vector<glm::vec3> points(static_cast<size_t>(count) + 1);
		const glm::vec3 way = to - from;
		const double v = glm::dot(way, up);
		const glm::vec3 flat = way - up * static_cast<float>(v);
		const double h = glm::length(flat), l = length;

		if (l * l <= (h * h + v * v) * 1.000001) {   // it does not reach: straight
			for (int i = 0; i <= count; i++) points[i] = from + way * (static_cast<float>(i) / static_cast<float>(count));
			return points;
		}
		if (h < 1e-3 * l) {   // one end over the other: down and up again
			const double down = (l - v) * 0.5;
			for (int i = 0; i <= count; i++) {
				const double s = l * i / count;
				points[i] = from + flat * static_cast<float>(s / l) + up * static_cast<float>(s < down ? -s : -down + (s - down));
			}
			return points;
		}
		// sinh(x) / x = sqrt(l^2 - v^2) / h, with x = h / 2a
		const double ratio = std::sqrt(l * l - v * v) / h;
		double low = 1e-6, high = 40.0;
		for (int i = 0; i < 80; i++) {
			const double x = (low + high) * 0.5;
			(std::sinh(x) / x < ratio ? low : high) = x;
		}
		const double x = (low + high) * 0.5, a = h / (2.0 * x);
		const double u0 = a * std::asinh(v / (2.0 * a * std::sinh(x))) - h * 0.5, s0 = a * std::sinh(u0 / a), y0 = a * std::cosh(u0 / a);
		const glm::vec3 along = flat / static_cast<float>(h);
		for (int i = 0; i <= count; i++) {
			const double u = a * std::asinh((s0 + l * i / count) / a);
			points[i] = from + along * static_cast<float>(u - u0) + up * static_cast<float>(a * std::cosh(u / a) - y0);
		}
		points.back() = to;
		return points;
	}

	void CableRope::Make(const std::vector<glm::vec3>& points, float length) {
		m_Points.clear();
		if (points.size() < 2) return;
		for (const glm::vec3& p : points) m_Points.push_back({ p, p, glm::vec3(0.0f) });
		m_Rest = std::max(length, 1e-3f) / static_cast<float>(points.size() - 1);
	}

	void CableRope::Hold(const glm::vec3* from, const glm::vec3* to) {
		m_HeldFrom = from != nullptr;
		m_HeldTo = to != nullptr;
		if (from) m_From = *from;
		if (to) m_To = *to;
	}

	void CableRope::Step(float dt, const Settings& settings, const Forces& forces, const Hits& hits) {
		if (m_Points.size() < 2 || dt <= 0.0f) return;
		const int substeps = std::clamp(settings.Substeps, 1, 32);
		const size_t last = m_Points.size() - 1;
		const float h = dt / static_cast<float>(substeps), drag = std::exp(-std::max(settings.Damping, 0.0f) * h);
		const float bend = std::clamp(settings.Stiffness, 0.0f, 1.0f);
		auto free = [&](size_t i) { return (i != 0 || !m_HeldFrom) && (i != last || !m_HeldTo) && static_cast<int>(i) != m_Grabbed; };
		glm::vec3 hand = m_Hand;
		if (m_Grabbed >= 0) {
			const auto within = [&](const glm::vec3& end, float rope) { const glm::vec3 d = hand - end; const float length = glm::length(d); if (length > rope && length > 1e-7f) hand = end + d * (rope / length); };
			for (int k = 0; k < 4; k++) {
				if (m_HeldTo) within(m_To, m_Rest * static_cast<float>(static_cast<int>(last) - m_Grabbed));
				if (m_HeldFrom) within(m_From, m_Rest * static_cast<float>(m_Grabbed));
			}
		}

		for (int s = 0; s < substeps; s++) {
			const float part = 1.0f / static_cast<float>(substeps - s);
			for (size_t i = 0; i <= last; i++) {
				Point& p = m_Points[i];
				p.Previous = p.Position;
				if (!free(i)) { p.Position += ((static_cast<int>(i) == m_Grabbed ? hand : i == 0 ? m_From : m_To) - p.Position) * part; continue; }
				p.Velocity = (p.Velocity + forces(p.Position, p.Velocity) * h) * drag;
				const float speed = glm::length(p.Velocity);
				if (speed > kMaxSpeed) p.Velocity *= kMaxSpeed / speed;
				p.Position += p.Velocity * h;
			}
			// Distances, forwards and backwards: a change crosses the whole rope each time
			auto keep = [&](size_t i, size_t j, float rest, float strength) {
				Point& a = m_Points[i]; Point& b = m_Points[j];
				const float wa = free(i) ? 1.0f : 0.0f, wb = free(j) ? 1.0f : 0.0f;
				const glm::vec3 d = b.Position - a.Position;
				const float length = glm::length(d);
				if (wa + wb == 0.0f || length < 1e-7f) return;
				const glm::vec3 fix = d * ((length - rest) / length * strength / (wa + wb));
				a.Position += fix * wa;
				b.Position -= fix * wb;
			};
			// (a rope that bends pulls the points that are two apart as far as they go)
			if (bend > 0.0f) for (size_t i = 0; i + 2 <= last; i++) keep(i, i + 2, m_Rest * 2.0f, bend * bend * 0.5f);
			for (int pass = 0; pass < 2; pass++) {
				for (size_t i = 0; i < last; i++) keep(i, i + 1, m_Rest, 1.0f);
				for (size_t i = last; i > 0; i--) keep(i - 1, i, m_Rest, 1.0f);
			}
			// Never farther from a held end than the rope that goes there
			auto reach = [&](const glm::vec3& end, bool fromStart) {
				for (size_t i = 0; i <= last; i++) {
					if (!free(i)) continue;
					const float most = m_Rest * static_cast<float>(fromStart ? i : last - i);
					const glm::vec3 d = m_Points[i].Position - end;
					const float length = glm::length(d);
					if (length > most && length > 1e-7f) m_Points[i].Position = end + d * (most / length);
				}
			};
			// (when the ends are too far apart it stretches: neither may win)
			if (Overstretch() <= 0.0f) {
				if (m_HeldFrom) reach(m_Points.front().Position, true);
				if (m_HeldTo) reach(m_Points.back().Position, false);
			}
			if (hits) for (size_t i = 0; i <= last; i++) if (free(i)) hits(m_Points[i].Previous, m_Points[i].Position);
			for (Point& p : m_Points) p.Velocity = (p.Position - p.Previous) / h;
		}
	}

	CableRope CableRope::CutAt(float fraction) {
		CableRope other;
		if (m_Points.size() < 3) return other;
		const size_t at = std::clamp<size_t>(static_cast<size_t>(std::lround(fraction * static_cast<float>(m_Points.size() - 1))), 1, m_Points.size() - 2);
		other.m_Points.assign(m_Points.begin() + static_cast<std::ptrdiff_t>(at), m_Points.end());
		other.m_Rest = m_Rest;
		other.m_HeldTo = m_HeldTo;
		other.m_To = m_To;
		if (m_Grabbed > static_cast<int>(at)) { other.m_Grabbed = m_Grabbed - static_cast<int>(at); other.m_Hand = m_Hand; m_Grabbed = -1; }
		m_Points.resize(at + 1);
		m_HeldTo = false;
		return other;
	}

	void CableRope::Push(const glm::vec3& at, const glm::vec3& speed, float radius) {
		for (Point& p : m_Points) {
			const float distance = glm::distance(p.Position, at);
			if (distance < radius) p.Velocity += speed * (1.0f - distance / radius);
		}
	}

	void CableRope::Blast(const glm::vec3& from, float speed, float radius) {
		for (Point& p : m_Points) {
			const glm::vec3 way = p.Position - from;
			const float distance = glm::length(way);
			if (distance < radius && distance > 1e-4f) p.Velocity += way / distance * speed * (1.0f - distance / radius);
		}
	}

	std::vector<glm::vec3> CableRope::Points() const {
		std::vector<glm::vec3> points;
		points.reserve(m_Points.size());
		for (const Point& p : m_Points) points.push_back(p.Position);
		return points;
	}

	float CableRope::Fastest() const {
		float most = 0.0f;
		for (const Point& p : m_Points) most = std::max(most, glm::length(p.Velocity));
		return most;
	}

	float CableRope::Overstretch() const {
		if (!m_HeldFrom || !m_HeldTo || m_Points.empty()) return 0.0f;
		return std::max(glm::distance(m_From, m_To) - Length(), 0.0f);
	}

	namespace CableTube {

		std::vector<Vertex> Vertices(const std::vector<glm::vec3>& points, float radius, int sides, float tile) {
			std::vector<Vertex> vertices;
			sides = std::max(sides, 3);
			if (points.size() < 2) return vertices;
			const size_t last = points.size() - 1;
			vertices.reserve(points.size() * (sides + 1) + 2 * (sides + 2));

			auto wayAt = [&](size_t i) {
				const glm::vec3 way = points[std::min(i + 1, last)] - points[i > 0 ? i - 1 : 0];
				const float length = glm::length(way);
				return length > 1e-7f ? way / length : glm::vec3(0.0f, 1.0f, 0.0f);
			};
			glm::vec3 way = wayAt(0), side = Sideways(way);
			const glm::vec3 firstWay = way, firstSide = side;
			float along = 0.0f;
			for (size_t i = 0; i <= last; i++) {
				if (i > 0) along += glm::distance(points[i], points[i - 1]);
				// The frame turns with the rope and never round it
				way = wayAt(i);
				side -= way * glm::dot(side, way);
				side = glm::dot(side, side) > 1e-8f ? glm::normalize(side) : Sideways(way);
				const glm::vec3 other = glm::cross(way, side);
				for (int k = 0; k <= sides; k++) {
					const float angle = glm::two_pi<float>() * static_cast<float>(k % sides) / static_cast<float>(sides);
					Vertex v;
					v.Normal = side * std::cos(angle) + other * std::sin(angle);
					v.Position = points[i] + v.Normal * radius;
					v.TexCoords = { static_cast<float>(k) / static_cast<float>(sides), along / std::max(tile, 1e-3f) };
					v.Tangent = other * std::cos(angle) - side * std::sin(angle);
					v.Bitangent = way;
					vertices.push_back(v);
				}
			}
			for (const bool end : { false, true }) {
				const glm::vec3 w = end ? way : firstWay, s = end ? side : firstSide, o = glm::cross(w, s), out = end ? w : -w, center = points[end ? last : 0];
				Vertex v;
				v.Normal = out;
				v.Tangent = s;
				v.Bitangent = glm::cross(out, s);
				v.Position = center;
				v.TexCoords = { 0.5f, 0.5f };
				vertices.push_back(v);
				for (int k = 0; k <= sides; k++) {
					const float angle = glm::two_pi<float>() * static_cast<float>(k % sides) / static_cast<float>(sides);
					v.Position = center + (s * std::cos(angle) + o * std::sin(angle)) * radius;
					v.TexCoords = { 0.5f + 0.5f * std::cos(angle), 0.5f + 0.5f * std::sin(angle) };
					vertices.push_back(v);
				}
			}
			return vertices;
		}

		std::vector<uint32_t> Indices(size_t points, int sides) {
			std::vector<uint32_t> indices;
			sides = std::max(sides, 3);
			if (points < 2) return indices;
			const uint32_t ring = static_cast<uint32_t>(sides) + 1;
			for (uint32_t i = 0; i + 1 < points; i++)
				for (uint32_t k = 0; k + 1 < ring; k++) {
					const uint32_t a = i * ring + k, b = a + 1, c = a + ring, d = c + 1;
					indices.insert(indices.end(), { a, b, d, a, d, c });
				}
			uint32_t cap = static_cast<uint32_t>(points) * ring;
			for (const bool end : { false, true }) {
				for (uint32_t k = 0; k + 1 < ring; k++) {
					if (end) indices.insert(indices.end(), { cap, cap + 1 + k, cap + 2 + k });
					else indices.insert(indices.end(), { cap, cap + 2 + k, cap + 1 + k });
				}
				cap += ring + 1;
			}
			return indices;
		}

	}

}
