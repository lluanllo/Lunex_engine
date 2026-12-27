#pragma once

/**
 * @file Chance.h
 * @brief Chance for the nature builder: a number for each piece and each question, not the next one of a row. Changing
 * how many leaves there are does not change where the branches are.
 */

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>

namespace Lunex::Nature {

	inline uint64_t Mix(uint64_t a, uint64_t b) {
		uint64_t x = a ^ (b + 0x9E3779B97F4A7C15ull + (a << 6) + (a >> 2));
		x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
		x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
		return x ^ (x >> 31);
	}
	// 0..1 and -1..1
	inline float Chance(uint64_t key, uint32_t question) { return static_cast<float>(Mix(key, question) >> 40) / 16777216.0f; }
	inline float Either(uint64_t key, uint32_t question) { return Chance(key, question) * 2.0f - 1.0f; }

	inline float LatticeValue(int x, int y, int z, uint32_t seed) {
		uint32_t h = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(y) * 0xD8163841u ^ static_cast<uint32_t>(z) * 0xCB1AB31Fu ^ seed * 0x9E3779B1u;
		h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
		h = (h ^ (h >> 12)) * 0x297A2D39u;
		return static_cast<float>((h ^ (h >> 15)) >> 8) / 16777216.0f;
	}
	// Smooth, -1..1, one bump per unit
	inline float Noise(const glm::vec3& p, uint32_t seed) {
		const glm::vec3 cell = glm::floor(p), f = p - cell, u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
		const int x = static_cast<int>(cell.x), y = static_cast<int>(cell.y), z = static_cast<int>(cell.z);
		auto edge = [&](int dy, int dz) { return glm::mix(LatticeValue(x, y + dy, z + dz, seed), LatticeValue(x + 1, y + dy, z + dz, seed), u.x); };
		return glm::mix(glm::mix(edge(0, 0), edge(1, 0), u.y), glm::mix(edge(0, 1), edge(1, 1), u.y), u.z) * 2.0f - 1.0f;
	}
	inline float Fractal(glm::vec3 p, int octaves, uint32_t seed) {
		float sum = 0.0f, size = 1.0f, all = 0.0f;
		for (int i = 0; i < octaves; i++) { sum += Noise(p, seed + i * 131u) * size; all += size; size *= 0.5f; p = p * 2.03f + glm::vec3(17.1f, 5.3f, 9.7f); }
		return sum / all;
	}

}
