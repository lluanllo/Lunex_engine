#pragma once

/**
 * @file AudioSpace.h
 * @brief What the place does to what is heard: how much of a zone is around the listener, which zones win over
 * others, what the walls let through, and game parameters that follow something of the scene. No state, no device.
 */

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace Lunex::AudioSpace {

	// The position and the turn of a transform, without its scale: zones are measured in metres
	inline glm::mat4 Frame(const glm::mat4& world) {
		glm::mat4 m = world;
		for (int i = 0; i < 3; i++) {
			const float length = glm::length(glm::vec3(world[i]));
			glm::vec4 axis(0.0f);
			axis[i] = 1.0f;
			m[i] = length > 1e-6f ? glm::vec4(glm::vec3(world[i]) / length, 0.0f) : axis;
		}
		return m;
	}

	// How far outside of a zone a point of its own space is, 0 inside. `size`: the whole box
	inline float OutsideSphere(const glm::vec3& local, float radius) { return std::max(glm::length(local) - radius, 0.0f); }
	inline float OutsideBox(const glm::vec3& local, const glm::vec3& size) { return glm::length(glm::max(glm::abs(local) - size * 0.5f, glm::vec3(0.0f))); }

	// 1 inside, 0 from `falloff` metres outside
	inline float Presence(float outside, float falloff) {
		if (outside <= 0.0f) return 1.0f;
		return std::clamp(1.0f - outside / std::max(falloff, 0.01f), 0.0f, 1.0f);
	}

	// How much of each zone is heard: one of a higher priority covers the others as far as the listener is in it
	// (a house in a forest). Zones of the same priority sound together
	struct Zone { float Presence = 0.0f; int Priority = 0; };
	inline std::vector<float> Weights(const std::vector<Zone>& zones) {
		std::vector<float> out;
		out.reserve(zones.size());
		for (const Zone& zone : zones) {
			float weight = zone.Presence;
			for (const Zone& other : zones) if (other.Priority > zone.Priority) weight *= 1.0f - other.Presence;
			out.push_back(weight);
		}
		return out;
	}

	// What a wall takes away from a sound behind it, by its surface (Footsteps::Surfaces): 0 nothing, 1 all it can
	inline float Blocks(const std::string& surface) {
		struct Wall { const char* Name; float Amount; };
		static constexpr Wall kWalls[] = { { "Grass", 0.2f }, { "Carpet", 0.45f }, { "Glass", 0.5f }, { "Water", 0.6f }, { "Snow", 0.6f }, { "Wood", 0.65f } };
		for (const Wall& wall : kWalls) if (surface == wall.Name) return wall.Amount;
		return 1.0f;
	}
	// One wall after another
	inline float Behind(float before, float wall) { return 1.0f - (1.0f - before) * (1.0f - wall); }

	// 0 at `zero`, 1 at `one`, which can be the lower one ("the closer, the more")
	inline float Map(float value, float zero, float one) {
		if (std::abs(one - zero) < 1e-6f) return value >= one ? 1.0f : 0.0f;
		return std::clamp((value - zero) / (one - zero), 0.0f, 1.0f);
	}
	// 1 between two hours, that can go past midnight, with `fade` hours of fade before and after
	inline float Hours(float hour, float from, float to, float fade = 1.0f) {
		auto wrap = [](float h) { h = std::fmod(h, 24.0f); return h < 0.0f ? h + 24.0f : h; };
		const float length = wrap(to - from), at = wrap(hour - from);
		if (at <= length) return 1.0f;
		const float outside = std::min(at - length, 24.0f - at);
		return std::clamp(1.0f - outside / std::max(fade, 0.01f), 0.0f, 1.0f);
	}
	// Towards `target`: `rise` seconds from 0 to 1, `fall` seconds back
	inline float Follow(float value, float target, float dt, float rise, float fall) {
		const float seconds = target > value ? rise : fall;
		if (seconds <= 1e-3f) return target;
		const float step = dt / seconds;
		return target > value ? std::min(value + step, target) : std::max(value - step, target);
	}

}
