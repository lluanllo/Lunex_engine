#include "stpch.h"
#include "BlockCompression.h"

#define STB_DXT_IMPLEMENTATION
#include <stb_dxt.h>

#include <algorithm>
#include <cstring>
#include <execution>
#include <numeric>

namespace Lunex::BlockCompression {

	namespace {
		struct Pixels {
			uint32_t Width = 0, Height = 0, Channels = 0;
			std::vector<uint8_t> Data;
		};

		// Half size, each pixel the average of the 2x2 it covers (edges of odd sizes repeat)
		Pixels Downsample(const Pixels& src) {
			Pixels dst;
			dst.Width = std::max(1u, src.Width / 2);
			dst.Height = std::max(1u, src.Height / 2);
			dst.Channels = src.Channels;
			dst.Data.resize(static_cast<size_t>(dst.Width) * dst.Height * dst.Channels);
			const uint32_t c = src.Channels;
			for (uint32_t y = 0; y < dst.Height; y++) {
				const uint32_t y0 = std::min(y * 2, src.Height - 1), y1 = std::min(y * 2 + 1, src.Height - 1);
				for (uint32_t x = 0; x < dst.Width; x++) {
					const uint32_t x0 = std::min(x * 2, src.Width - 1), x1 = std::min(x * 2 + 1, src.Width - 1);
					const uint8_t* a = &src.Data[(static_cast<size_t>(y0) * src.Width + x0) * c];
					const uint8_t* b = &src.Data[(static_cast<size_t>(y0) * src.Width + x1) * c];
					const uint8_t* d = &src.Data[(static_cast<size_t>(y1) * src.Width + x0) * c];
					const uint8_t* e = &src.Data[(static_cast<size_t>(y1) * src.Width + x1) * c];
					uint8_t* out = &dst.Data[(static_cast<size_t>(y) * dst.Width + x) * c];
					for (uint32_t k = 0; k < c; k++) out[k] = static_cast<uint8_t>((a[k] + b[k] + d[k] + e[k] + 2) / 4);
				}
			}
			return dst;
		}

		uint32_t BlockBytes(RHI::TextureFormat format) { return format == RHI::TextureFormat::BC3 ? 16u : 8u; }

		// One level: blocks of 4x4 pixels (pixels past the edge repeat the last row / column)
		void EncodeLevel(const Pixels& level, RHI::TextureFormat format, uint8_t* out) {
			const uint32_t blocksX = (level.Width + 3) / 4, blocksY = (level.Height + 3) / 4;
			const uint32_t bytes = BlockBytes(format);
			std::vector<uint32_t> rows(blocksY);
			std::iota(rows.begin(), rows.end(), 0u);
			std::for_each(std::execution::par, rows.begin(), rows.end(), [&](uint32_t by) {
				uint8_t block[64];
				for (uint32_t bx = 0; bx < blocksX; bx++) {
					for (uint32_t py = 0; py < 4; py++) {
						const uint32_t y = std::min(by * 4 + py, level.Height - 1);
						for (uint32_t px = 0; px < 4; px++) {
							const uint32_t x = std::min(bx * 4 + px, level.Width - 1);
							const uint8_t* src = &level.Data[(static_cast<size_t>(y) * level.Width + x) * level.Channels];
							if (level.Channels == 1) block[py * 4 + px] = src[0];
							else std::memcpy(&block[(py * 4 + px) * 4], src, 4);
						}
					}
					uint8_t* dst = out + (static_cast<size_t>(by) * blocksX + bx) * bytes;
					if (format == RHI::TextureFormat::BC4) stb_compress_bc4_block(dst, block);
					else stb_compress_dxt_block(dst, block, format == RHI::TextureFormat::BC3 ? 1 : 0, STB_DXT_NORMAL);
				}
			});
		}

		size_t LevelSize(uint32_t width, uint32_t height, RHI::TextureFormat format) {
			return static_cast<size_t>((width + 3) / 4) * ((height + 3) / 4) * BlockBytes(format);
		}
	}

	Image Encode(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t channels) {
		Image image;
		if (!pixels || width == 0 || height == 0 || (channels != 1 && channels != 4)) return image;

		Pixels level;
		level.Width = width;
		level.Height = height;
		level.Channels = channels;
		level.Data.assign(pixels, pixels + static_cast<size_t>(width) * height * channels);

		if (channels == 1) image.Format = RHI::TextureFormat::BC4;
		else {
			bool opaque = true;
			for (size_t i = 3; i < level.Data.size() && opaque; i += 4) opaque = level.Data[i] == 255;
			image.Format = opaque ? RHI::TextureFormat::BC1 : RHI::TextureFormat::BC3;
		}
		image.Width = width;
		image.Height = height;

		// Sizes first: one allocation for every level
		size_t total = 0;
		for (uint32_t w = width, h = height;; w = std::max(1u, w / 2), h = std::max(1u, h / 2)) {
			image.Levels.push_back({ w, h, total, LevelSize(w, h, image.Format) });
			total += image.Levels.back().Size;
			if (w == 1 && h == 1) break;
		}
		image.Data.resize(total);

		for (size_t i = 0; i < image.Levels.size(); i++) {
			if (i > 0) level = Downsample(level);
			EncodeLevel(level, image.Format, image.Data.data() + image.Levels[i].Offset);
		}
		return image;
	}

	Image DropLevels(const Image& image, uint32_t count) {
		Image smaller;
		if (count >= image.Levels.size()) return smaller;
		const Level& first = image.Levels[count];
		smaller.Width = first.Width;
		smaller.Height = first.Height;
		smaller.Format = image.Format;
		smaller.Data.assign(image.Data.begin() + first.Offset, image.Data.end());
		for (size_t i = count; i < image.Levels.size(); i++) {
			Level l = image.Levels[i];
			l.Offset -= first.Offset;
			smaller.Levels.push_back(l);
		}
		return smaller;
	}

}
