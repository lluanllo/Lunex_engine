#pragma once

/**
 * @file ShadowReach.h
 * @brief Where something has to be to throw a shadow into what is seen: the volume a camera sees, drawn out towards a light of
 * parallel rays. What is out of it would only shadow what nobody sees. No graphics API.
 */

#include <glm/glm.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

namespace Lunex {

	inline constexpr int kMostReachPlanes = 12;

	// `corners`: of the volume, near and far for each corner of the image: (-1, -1), (1, -1), (-1, 1), (1, 1). `toLight`: unit.
	// Inside: dot(xyz, p) + w >= 0 for all of them. How many planes, 0 when the volume has no size
	inline int ReachOfShadows(const glm::vec3 (&corners)[8], const glm::vec3& toLight, float margin, glm::vec4 (&planes)[kMostReachPlanes]) {
		glm::vec3 middle(0.0f);
		for (const glm::vec3& c : corners) middle += c / 8.0f;
		int count = 0;
		// (whatever the rounding did to its direction, all of the volume is inside each plane)
		const auto add = [&](const glm::vec3& n) {
			float w = -FLT_MAX;
			for (const glm::vec3& c : corners) w = std::max(w, -glm::dot(n, c - middle));
			planes[count++] = glm::vec4(n, w - glm::dot(n, middle) + margin);
		};
		// The sides that look away from the light: nothing behind them reaches what is in front
		constexpr int kSides[6][4] = { { 0, 2, 6, 4 }, { 1, 3, 7, 5 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 1, 3, 2 }, { 4, 5, 7, 6 } };
		for (const int(&side)[4] : kSides) {
			glm::vec3 n = glm::cross(corners[side[2]] - corners[side[0]], corners[side[3]] - corners[side[1]]);
			const float size = glm::length(n);
			if (!(size > 1e-12f)) continue;   // (a camera whose near plane is a point)
			n /= size;
			if (glm::dot(n, middle - corners[side[0]]) < 0.0f) n = -n;
			if (glm::dot(n, toLight) < 0.0f) continue;
			add(n);
		}
		// And around, its outline as the light sees it
		const glm::vec3 x = glm::normalize(glm::cross(toLight, std::abs(toLight.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0))), y = glm::cross(toLight, x);
		std::vector<glm::vec2> flat;
		for (const glm::vec3& c : corners) flat.push_back({ glm::dot(c - middle, x), glm::dot(c - middle, y) });
		std::sort(flat.begin(), flat.end(), [](const glm::vec2& a, const glm::vec2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
		const auto turn = [](const glm::vec2& a, const glm::vec2& b, const glm::vec2& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
		std::vector<glm::vec2> hull;
		for (int half = 0; half < 2; half++) {
			const size_t from = hull.size();
			for (const glm::vec2& p : flat) {
				while (hull.size() >= from + 2 && turn(hull[hull.size() - 2], hull.back(), p) <= 0.0f) hull.pop_back();
				hull.push_back(p);
			}
			hull.pop_back();
			std::reverse(flat.begin(), flat.end());
		}
		if (hull.size() < 3 || count + static_cast<int>(hull.size()) > kMostReachPlanes) return 0;
		for (size_t i = 0; i < hull.size(); i++) {
			const glm::vec2 a = hull[i], along = hull[(i + 1) % hull.size()] - a;
			const float length = glm::length(along);
			if (!(length > 1e-9f)) continue;
			const glm::vec2 in = glm::vec2(-along.y, along.x) / length;   // (the hull turns to the left)
			add(x * in.x + y * in.y);
		}
		return count;
	}

}
