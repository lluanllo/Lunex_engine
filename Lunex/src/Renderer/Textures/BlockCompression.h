#pragma once

/**
 * @file BlockCompression.h
 * @brief 8 bit images made into GPU block compressed textures, with their whole mip chain
 * (made on the CPU: compressed levels cannot be filtered by the GPU).
 *
 *  - one channel           -> BC4 (4 bits per pixel)
 *  - every pixel opaque    -> BC1 (4 bits per pixel)
 *  - with transparency     -> BC3 (8 bits per pixel)
 *
 * Color images (albedo, emission, sRGB image nodes) take the sRGB forms of BC1 / BC3: the GPU
 * turns their texels into linear light before it filters them, and their mips are averaged in
 * linear light too. Data images (normals, roughness, masks) keep the plain forms.
 *
 * A 4096x4096 RGBA8 texture with mips takes 85 MB of video memory; as BC1, 11 MB.
 * Pure CPU work: runs on any thread.
 */

#include "RHI/RHITypes.h"

#include <cstdint>
#include <vector>

namespace Lunex::BlockCompression {

	struct Level {
		uint32_t Width = 0, Height = 0;
		size_t Offset = 0, Size = 0;   // in Image::Data
	};

	struct Image {
		uint32_t Width = 0, Height = 0;   // level 0
		RHI::TextureFormat Format = RHI::TextureFormat::None;
		std::vector<Level> Levels;        // level 0 first, down to 1x1
		std::vector<uint8_t> Data;

		bool IsValid() const { return Width > 0 && Height > 0 && !Levels.empty() && !Data.empty(); }
	};

	// `pixels`: rows of `width` pixels with 1 or 4 channels. `color`: the bytes are sRGB colors
	Image Encode(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t channels, bool color = false);

	// Level 0 as pixels again: 1 channel for BC4, 4 for the others. Empty when the format is another
	std::vector<uint8_t> Decode(const Image& image);

	// The same image without its `count` largest levels (when the full size does not fit in memory)
	Image DropLevels(const Image& image, uint32_t count);

}
