#pragma once

/**
 * @file TemporalJitter.h
 * @brief Sub-pixel offsets of the meshes for temporal anti-aliasing and upscaling: Halton
 * (2, 3), 8 frames by default, so the pixel's area is covered evenly over time.
 */

#include <glm/glm.hpp>

#include <cstdint>

namespace Lunex::VulkanScene {

	inline float Halton(uint32_t index, uint32_t base) {
		float f = 1.0f, r = 0.0f;
		for (; index > 0; index /= base) {
			f /= static_cast<float>(base);
			r += f * static_cast<float>(index % base);
		}
		return r;
	}

	// Clip-space offset of frame `frame` for a w x h image (within one pixel), `phases` frames per cycle
	inline glm::vec2 TemporalJitter(uint64_t frame, uint32_t w, uint32_t h, uint32_t phases = 8) {
		const uint32_t i = static_cast<uint32_t>(frame % phases) + 1;
		return glm::vec2((Halton(i, 2) - 0.5f) * 2.0f / static_cast<float>(w), (Halton(i, 3) - 0.5f) * 2.0f / static_cast<float>(h));
	}

}
