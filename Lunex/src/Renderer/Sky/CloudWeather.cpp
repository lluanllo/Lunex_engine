#include "stpch.h"
#include "CloudWeather.h"
#include "SkyState.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		// ---- The noise of raster/volume/cloud_noise.comp, the same bits ----
		glm::vec3 Hash01(glm::ivec3 c, int period, uint32_t seed) {
			const auto wrap = [period](int v) { return static_cast<uint32_t>(((v % period) + period) % period); };
			glm::uvec3 v = glm::uvec3(wrap(c.x), wrap(c.y), wrap(c.z)) + glm::uvec3(seed, seed * 7u, seed * 13u);
			v = v * 1664525u + 1013904223u;
			v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
			v ^= v >> 16u;
			v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
			return glm::vec3(v) * (1.0f / 4294967295.0f);
		}

		float Worley(glm::vec3 p, int freq, uint32_t seed) {
			p *= static_cast<float>(freq);
			const glm::ivec3 cell(glm::floor(p));
			const glm::vec3 f = p - glm::vec3(cell);
			float d2 = 1.0f;
			for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
				const glm::ivec3 o(x, y, z);
				const glm::vec3 d = glm::vec3(o) + Hash01(cell + o, freq, seed) - f;
				d2 = std::min(d2, glm::dot(d, d));
			}
			return 1.0f - std::sqrt(d2);
		}

		float Perlin(glm::vec3 p, int freq, uint32_t seed) {
			p *= static_cast<float>(freq);
			const glm::ivec3 c(glm::floor(p));
			const glm::vec3 f = p - glm::vec3(c), u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
			float v[8];
			for (int i = 0; i < 8; i++) {
				const glm::ivec3 o(i & 1, (i >> 1) & 1, i >> 2);
				v[i] = glm::dot(Hash01(c + o, freq, seed) * 2.0f - 1.0f, f - glm::vec3(o));
			}
			return glm::mix(glm::mix(glm::mix(v[0], v[1], u.x), glm::mix(v[2], v[3], u.x), u.y), glm::mix(glm::mix(v[4], v[5], u.x), glm::mix(v[6], v[7], u.x), u.y), u.z);
		}

		float PerlinFbm(const glm::vec3& p, int freq, int octaves, uint32_t seed) {
			float sum = 0.0f, amp = 1.0f, norm = 0.0f;
			for (int i = 0; i < octaves; i++) { sum += amp * Perlin(p, freq, seed + static_cast<uint32_t>(i) * 17u); norm += amp; amp *= 0.55f; freq *= 2; }
			return sum / norm;
		}
	}

	glm::vec2 CloudMap::At(const glm::vec2& uv) const {
		const glm::vec2 border = glm::min(uv, 1.0f - uv);
		const float inside = glm::smoothstep(0.0f, 0.05f, std::min(border.x, border.y));
		if (inside <= 0.0f || Pixels.size() != static_cast<size_t>(kSize) * kSize) return glm::vec2(0.5f);
		const glm::vec2 p = uv * static_cast<float>(kSize) - 0.5f, cell = glm::floor(p), f = p - cell;
		const auto pixel = [this](int x, int y) {
			const glm::vec2 v(Pixels[static_cast<size_t>(std::clamp(y, 0, kSize - 1)) * kSize + std::clamp(x, 0, kSize - 1)]);
			return v / 255.0f;
		};
		const int x = static_cast<int>(cell.x), y = static_cast<int>(cell.y);
		const glm::vec2 value = glm::mix(glm::mix(pixel(x, y), pixel(x + 1, y), f.x), glm::mix(pixel(x, y + 1), pixel(x + 1, y + 1), f.x), f.y);
		return glm::mix(glm::vec2(0.5f), value, inside);
	}

	namespace CloudWeather {

		float Noise(int number, const glm::vec2& uv) {
			const glm::vec3 p(uv - glm::floor(uv), 0.137f);
			const uint32_t seed = static_cast<uint32_t>(number) * 101u;
			return glm::clamp(0.5f + 1.3f * PerlinFbm(p, 5, 3, seed + 41u) + 0.5f * (Worley(p, 11, seed + 43u) - 0.45f), 0.0f, 1.0f);
		}

		float Cover(float noise, float coverage, float painted) {
			const float from = 1.0f - glm::clamp(coverage, 0.0f, 1.0f) * 1.2f, cover = glm::smoothstep(from, from + 0.5f, noise);
			return painted < 0.5f ? cover * painted * 2.0f : glm::mix(cover, 1.0f, painted * 2.0f - 1.0f);
		}

		glm::vec2 MapPlace(const CloudParams& c, const glm::vec2& at) { return (at - c.MapCenter) / (std::max(c.MapSize, 0.1f) * 1000.0f) + 0.5f; }

		float At(const CloudParams& c, const glm::vec2& drift, const CloudMap* map, const glm::vec2& at) {
			return Cover(Noise(c.Seed, (at - drift) / (std::max(c.WeatherScale, 1.0f) * 1000.0f)), c.Coverage, map ? map->At(MapPlace(c, at)).x : 0.5f);
		}
	}

}
