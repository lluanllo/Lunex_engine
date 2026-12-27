#pragma once

/**
 * @file CloudWeather.h
 * @brief Where the volumetric clouds are, on the CPU: the weather noise of raster/volume/cloud_noise.comp and the map painted
 * over it (raster/lib/clouds.glsl reads both the same way). For the lightning, the Cloud Map panel and games.
 */

#include <glm/glm.hpp>
#include <glm/gtc/type_precision.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	struct CloudParams;

	// A square of the world seen from above: the first row is its north (-Z). r how much cloud, g how tall: 0 none (or flat),
	// 128 what the settings of the clouds say, 255 covered (or towers)
	struct CloudMap {
		static constexpr int kSize = 256;
		static constexpr uint8_t kAutomatic = 128;
		std::vector<glm::u8vec2> Pixels = std::vector<glm::u8vec2>(kSize * kSize, glm::u8vec2(kAutomatic));
		uint64_t Version = NextVersion();       // of the contents

		static uint64_t NextVersion() { static uint64_t last = 0; return ++last; }
		// 0 to 1 at a place of the map (0 to 1, y to the south); 0.5 outside. Its border fades into the sky around it
		glm::vec2 At(const glm::vec2& uv) const;
	};

	namespace CloudWeather {
		// The noise at a place of its tile (0 to 1)
		float Noise(int seed, const glm::vec2& uv);
		// How much of the sky is covered (0 to 1): that noise, the coverage, and what is painted there (0.5: nothing)
		float Cover(float noise, float coverage, float painted);
		glm::vec2 MapPlace(const CloudParams& clouds, const glm::vec2& at);
		// At a point of the world. `drift`: how far the wind took them; `map` can be null
		float At(const CloudParams& clouds, const glm::vec2& drift, const CloudMap* map, const glm::vec2& at);
	}

}
