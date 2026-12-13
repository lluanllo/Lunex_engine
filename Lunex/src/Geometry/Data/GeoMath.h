#pragma once

/**
 * @file GeoMath.h
 * @brief Math the geometry code shares: Euler rotations (radians, XYZ order, the engine's Y-up
 * axes), transforms, the hash behind every random value (stable per element ID and seed), and
 * polygon triangulation.
 */

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace Lunex::Geo::GeoMath {

	inline glm::mat3 EulerToMatrix(const glm::vec3& r) {
		const float cx = std::cos(r.x), sx = std::sin(r.x), cy = std::cos(r.y), sy = std::sin(r.y), cz = std::cos(r.z), sz = std::sin(r.z);
		const glm::mat3 X(1, 0, 0, 0, cx, sx, 0, -sx, cx);
		const glm::mat3 Y(cy, 0, -sy, 0, 1, 0, sy, 0, cy);
		const glm::mat3 Z(cz, sz, 0, -sz, cz, 0, 0, 0, 1);
		return Z * Y * X;
	}

	// The XYZ Euler angles of a rotation matrix (inverse of EulerToMatrix)
	inline glm::vec3 MatrixToEuler(const glm::mat3& m) {
		const float sy = -m[0][2];
		if (std::abs(sy) < 0.99999f) return { std::atan2(m[1][2], m[2][2]), std::asin(glm::clamp(sy, -1.0f, 1.0f)), std::atan2(m[0][1], m[0][0]) };
		return { std::atan2(-m[2][1], m[1][1]), sy > 0 ? 1.5707963f : -1.5707963f, 0.0f };
	}

	// Rotation whose Y axis points along `direction` (the engine's up: instances standing on a
	// surface), X kept as level as possible
	inline glm::vec3 AlignYTo(const glm::vec3& direction) {
		const float length = glm::length(direction);
		if (length < 1e-8f) return glm::vec3(0.0f);
		const glm::vec3 y = direction / length;
		glm::vec3 x = glm::cross(y, glm::vec3(0.0f, 0.0f, 1.0f));
		if (glm::dot(x, x) < 1e-8f) x = glm::vec3(1.0f, 0.0f, 0.0f);
		x = glm::normalize(x);
		return MatrixToEuler(glm::mat3(x, y, glm::cross(x, y)));
	}

	inline glm::mat4 Compose(const glm::vec3& translation, const glm::vec3& rotation, const glm::vec3& scale) {
		glm::mat4 m(EulerToMatrix(rotation));
		m[0] *= scale.x; m[1] *= scale.y; m[2] *= scale.z;
		m[3] = glm::vec4(translation, 1.0f);
		return m;
	}

	// 32-bit integer hash (lowbias32): the same inputs give the same random value on every run
	inline uint32_t Hash(uint32_t x) {
		x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
		return x;
	}
	inline uint32_t Hash(uint32_t a, uint32_t b) { return Hash(a ^ Hash(b + 0x9e3779b9U)); }
	inline uint32_t Hash(uint32_t a, uint32_t b, uint32_t c) { return Hash(Hash(a, b), c); }
	inline float HashFloat(uint32_t a, uint32_t b, uint32_t c = 0) { return static_cast<float>(Hash(a, b, c) >> 8) / 16777216.0f; }

	// Newell normal of a polygon (not normalized: its length is twice the area)
	inline glm::vec3 PolygonNormal(const glm::vec3* points, size_t count) {
		glm::vec3 n(0.0f);
		for (size_t i = 0; i < count; i++) {
			const glm::vec3& a = points[i];
			const glm::vec3& b = points[(i + 1) % count];
			n += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
		}
		return n;
	}

	// Triangles (indices into `points`) of a simple polygon, wound like the polygon (ear clipping)
	inline std::vector<std::array<int, 3>> TriangulatePolygon(const std::vector<glm::vec3>& points) {
		std::vector<std::array<int, 3>> triangles;
		const size_t n = points.size();
		if (n < 3) return triangles;
		glm::vec3 normal = PolygonNormal(points.data(), n);
		const float length = glm::length(normal);
		std::vector<int> left(n);
		for (size_t i = 0; i < n; i++) left[i] = static_cast<int>(i);
		if (length > 1e-20f && n > 3) {
			normal /= length;
			// 2D basis in which the polygon runs counter-clockwise
			const glm::vec3 u = glm::normalize(std::abs(normal.x) < 0.9f ? glm::cross(glm::vec3(1, 0, 0), normal) : glm::cross(glm::vec3(0, 1, 0), normal));
			const glm::vec3 v = glm::cross(normal, u);
			std::vector<glm::vec2> p(n);
			for (size_t i = 0; i < n; i++) p[i] = { glm::dot(points[i], u), glm::dot(points[i], v) };
			auto cross = [](const glm::vec2& a, const glm::vec2& b, const glm::vec2& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
			size_t guard = 0;
			while (left.size() > 3 && guard++ < n * n) {
				bool clipped = false;
				for (size_t i = 0; i < left.size(); i++) {
					const int a = left[(i + left.size() - 1) % left.size()], b = left[i], c = left[(i + 1) % left.size()];
					if (cross(p[a], p[b], p[c]) <= 1e-12f) continue;   // reflex or flat corner
					bool ear = true;
					for (int k : left) {
						if (k == a || k == b || k == c) continue;
						if (cross(p[a], p[b], p[k]) >= 0.0f && cross(p[b], p[c], p[k]) >= 0.0f && cross(p[c], p[a], p[k]) >= 0.0f) { ear = false; break; }
					}
					if (!ear) continue;
					triangles.push_back({ a, b, c });
					left.erase(left.begin() + i);
					clipped = true;
					break;
				}
				if (!clipped) break;   // degenerate: fan what is left
			}
		}
		for (size_t i = 1; i + 1 < left.size(); i++) triangles.push_back({ left[0], left[i], left[i + 1] });
		return triangles;
	}

}
