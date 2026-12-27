#pragma once

/**
 * @file DecalBox.h
 * @brief The box a decal is projected in: from -0.5 to 0.5, down its Y axis, with the top of its picture towards -Z
 */

#include <glm/glm.hpp>

#include <cmath>

namespace Lunex::DecalList {

	// The box of a decal of this size on a surface: it looks at it, and `turn` (radians) turns it around its normal
	inline glm::mat4 OnSurface(const glm::vec3& point, const glm::vec3& normal, const glm::vec3& size, float turn) {
		const glm::vec3 up = glm::length(normal) > 1e-5f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
		// On a wall the picture stands: its top (-Z) towards the sky. On the floor, towards -Z of the world
		glm::vec3 top = std::abs(up.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, -1.0f);
		top = glm::normalize(top - up * glm::dot(top, up));
		const glm::vec3 side = glm::cross(top, up), back = -top;
		const float c = std::cos(turn), s = std::sin(turn);
		glm::mat4 world(1.0f);
		world[0] = glm::vec4((side * c + back * s) * size.x, 0.0f);
		world[1] = glm::vec4(up * size.y, 0.0f);
		world[2] = glm::vec4((back * c - side * s) * size.z, 0.0f);
		world[3] = glm::vec4(point, 1.0f);
		return world;
	}

}
