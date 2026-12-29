#pragma once

/**
 * @file ParticleProgram.h
 * @brief What an emitter made with nodes has besides the settings of a ParticleSystemComponent: a table of the places its
 * particles are born at, their color and size along the life, forces with a place, and a trail. It never changes once made.
 */

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace Lunex {

	struct ParticleProgram {
		static constexpr int kLifeSamples = 64, kMaxForces = 8;

		// As raster/particles/common.glsl reads it. Life, Velocity and Size: share of the largest of the
		// emitter, which is what its ranges hold
		struct Birth {
			glm::vec3 Position{ 0.0f };
			float Life = 1.0f;
			glm::vec3 Velocity{ 0.0f };
			float Size = 1.0f;
			glm::vec3 Normal{ 0.0f, 1.0f, 0.0f };
			uint32_t Color = 0xFFFFFFFFu;
		};
		static_assert(sizeof(Birth) == 48);

		// In the space of the emitter
		struct Force {
			glm::vec3 Position{ 0.0f };
			float Radius = 0.0f;                 // 0 = everywhere
			glm::vec3 Axis{ 0.0f, 1.0f, 0.0f };
			float IsVortex = 0.0f;
			float Strength = 0.0f, Pull = 0.0f, Lift = 0.0f, Unused = 0.0f;
		};
		static_assert(sizeof(Force) == 48);

		std::vector<Birth> Births;
		std::vector<Force> Forces;
		float Jitter = 0.0f;                     // radius of the disc around each birth
		glm::vec3 Wind{ 0.0f }, Push{ 0.0f };    // speed of the air, m/s2
		std::array<glm::vec4, kLifeSamples> Color;
		std::array<float, kLifeSamples> Size;
		float TrailLength = 0.0f, TrailWidth = 0.0f, TrailEnd = 0.0f;   // seconds, x the size of the particle
		int TrailPoints = 0;                     // 0 = no trail
		bool ShowSprite = true;
		struct { float Fuel = 0.0f, Temperature = 0.0f, Smoke = 0.0f, Flow = 0.0f, Radius = 0.1f, InheritVelocity = 1.0f; } Gas;   // fed by its particles; Flow 0 = none

		template<typename T>
		static T Sample(const std::array<T, kLifeSamples>& table, float t) {
			const float x = glm::clamp(t, 0.0f, 1.0f) * static_cast<float>(kLifeSamples - 1);
			const int i = glm::min(static_cast<int>(x), kLifeSamples - 2);
			return glm::mix(table[i], table[i + 1], x - static_cast<float>(i));
		}
	};

}
