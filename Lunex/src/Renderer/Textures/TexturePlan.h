#pragma once

/**
 * @file TexturePlan.h
 * @brief Which textures give up their largest levels when the video memory is full, and which get them
 * back: numbers only, no GPU (TextureStreaming does what it says).
 */

#include <cstdint>
#include <vector>

namespace Lunex::TextureStreaming {

	constexpr uint32_t kSmallest = 256;   // no texture is left smaller than this

	struct Item {
		uint32_t Size = 0;         // side of the whole texture, the longest
		uint64_t Bytes = 0;        // whole, with its levels
		uint32_t Dropped = 0;      // largest levels that are not in memory now
		float Pixels = 0.0f;       // it is seen as big as this (one repetition of it). 0: nobody uses it
		bool Busy = false;         // it is being read
	};
	struct Step { uint32_t Item = 0; uint32_t Dropped = 0; };

	uint64_t BytesOf(const Item& item, uint32_t dropped);
	// The levels that would not be seen. `bias`: how many more to do without when even so it does not fit
	uint32_t Unseen(const Item& item, uint32_t bias);
	// What changes now, with `used` of `limit` bytes taken: first out what is seen least for its size, and back in
	// what lacks most, only as far as it fits
	std::vector<Step> Plan(const std::vector<Item>& items, uint64_t used, uint64_t limit, uint32_t& bias);

}
