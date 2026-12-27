#include "stpch.h"
#include "BlockCompression.h"

#define STB_DXT_IMPLEMENTATION
#include <stb_dxt.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <execution>
#include <numeric>

namespace Lunex::BlockCompression {

	namespace {
		struct Pixels {
			uint32_t Width = 0, Height = 0, Channels = 0;
			std::vector<uint8_t> Data;
		};

		// sRGB byte -> linear light, and back (rounded to the nearest byte)
		const std::array<float, 256>& ToLinear() {
			static const std::array<float, 256> table = [] {
				std::array<float, 256> t{};
				for (int i = 0; i < 256; i++) {
					const float c = i / 255.0f;
					t[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
				}
				return t;
			}();
			return table;
		}

		uint8_t ToSrgb(float linear) {
			// 4096 steps: finer than the darkest byte steps of sRGB
			static const std::array<uint8_t, 4097> table = [] {
				std::array<uint8_t, 4097> t{};
				for (int i = 0; i <= 4096; i++) {
					const float l = i / 4096.0f;
					const float c = l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f;
					t[i] = static_cast<uint8_t>(std::clamp(c * 255.0f + 0.5f, 0.0f, 255.0f));
				}
				return t;
			}();
			return table[static_cast<size_t>(std::clamp(linear, 0.0f, 1.0f) * 4096.0f + 0.5f)];
		}

		// Half size, each pixel the average of the 2x2 it covers (edges of odd sizes repeat).
		// Color images average light, not sRGB bytes: a fine black and white pattern turns the
		// gray of half the light (188), not the darker byte average (128). Alpha stays linear.
		Pixels Downsample(const Pixels& src, bool color) {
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
					if (color) {
						const auto& lin = ToLinear();
						for (uint32_t k = 0; k < 3; k++) out[k] = ToSrgb((lin[a[k]] + lin[b[k]] + lin[d[k]] + lin[e[k]]) * 0.25f);
						out[3] = static_cast<uint8_t>((a[3] + b[3] + d[3] + e[3] + 2) / 4);
					}
					else {
						for (uint32_t k = 0; k < c; k++) out[k] = static_cast<uint8_t>((a[k] + b[k] + d[k] + e[k] + 2) / 4);
					}
				}
			}
			return dst;
		}

		bool IsBC3(RHI::TextureFormat format) { return format == RHI::TextureFormat::BC3 || format == RHI::TextureFormat::BC3_SRGB; }
		uint32_t BlockBytes(RHI::TextureFormat format) { return IsBC3(format) ? 16u : 8u; }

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
					else stb_compress_dxt_block(dst, block, IsBC3(format) ? 1 : 0, STB_DXT_NORMAL);
				}
			});
		}

		size_t LevelSize(uint32_t width, uint32_t height, RHI::TextureFormat format) {
			return static_cast<size_t>((width + 3) / 4) * ((height + 3) / 4) * BlockBytes(format);
		}
	}

	namespace {
		// The 16 values of a block of one channel (BC4, and the alpha of BC3)
		void DecodeChannel(const uint8_t* block, uint8_t* out, size_t stride) {
			const int a = block[0], b = block[1];
			uint8_t table[8] = { block[0], block[1] };
			for (int i = 1; i < 7; i++)
				table[i + 1] = static_cast<uint8_t>(a > b ? ((7 - i) * a + i * b) / 7 : i < 5 ? ((5 - i) * a + i * b) / 5 : i == 5 ? 0 : 255);
			uint64_t bits = 0;
			for (int i = 0; i < 6; i++) bits |= static_cast<uint64_t>(block[2 + i]) << (8 * i);
			for (int i = 0; i < 16; i++) out[i * stride] = table[(bits >> (3 * i)) & 7];
		}

		// `opaque`: BC1, whose blocks may have three colors and black (the ones of BC3 always have four)
		void DecodeColors(const uint8_t* block, uint8_t* rgba, bool bc1) {
			const uint32_t c[2] = { block[0] | (static_cast<uint32_t>(block[1]) << 8), block[2] | (static_cast<uint32_t>(block[3]) << 8) };
			int table[4][3] = {};
			for (int i = 0; i < 2; i++) {
				const int r = (c[i] >> 11) & 31, g = (c[i] >> 5) & 63, b = c[i] & 31;
				table[i][0] = (r << 3) | (r >> 2); table[i][1] = (g << 2) | (g >> 4); table[i][2] = (b << 3) | (b >> 2);
			}
			const bool four = !bc1 || c[0] > c[1];
			for (int k = 0; k < 3; k++) {
				table[2][k] = four ? (2 * table[0][k] + table[1][k]) / 3 : (table[0][k] + table[1][k]) / 2;
				table[3][k] = four ? (table[0][k] + 2 * table[1][k]) / 3 : 0;
			}
			for (int i = 0; i < 16; i++) {
				const int* color = table[(block[4 + i / 4] >> (2 * (i % 4))) & 3];
				for (int k = 0; k < 3; k++) rgba[i * 4 + k] = static_cast<uint8_t>(color[k]);
			}
		}
	}

	std::vector<uint8_t> Decode(const Image& image) {
		const bool one = image.Format == RHI::TextureFormat::BC4, alpha = IsBC3(image.Format);
		if (!image.IsValid() || (!one && !alpha && image.Format != RHI::TextureFormat::BC1 && image.Format != RHI::TextureFormat::BC1_SRGB)) return {};
		const Level& level = image.Levels.front();
		const uint32_t across = (level.Width + 3) / 4, down = (level.Height + 3) / 4, bytes = BlockBytes(image.Format), channels = one ? 1 : 4;
		if (level.Offset + static_cast<size_t>(across) * down * bytes > image.Data.size()) return {};

		std::vector<uint8_t> pixels(static_cast<size_t>(level.Width) * level.Height * channels);
		uint8_t texels[16 * 4];
		for (uint32_t by = 0; by < down; by++)
			for (uint32_t bx = 0; bx < across; bx++) {
				const uint8_t* block = image.Data.data() + level.Offset + (static_cast<size_t>(by) * across + bx) * bytes;
				if (one) DecodeChannel(block, texels, 1);
				else {
					for (int i = 0; i < 16; i++) texels[i * 4 + 3] = 255;
					if (alpha) DecodeChannel(block, texels + 3, 4);
					DecodeColors(alpha ? block + 8 : block, texels, !alpha);
				}
				for (uint32_t y = 0; y < std::min(4u, level.Height - by * 4); y++) {
					const uint32_t width = std::min(4u, level.Width - bx * 4);
					std::copy_n(texels + y * 4 * channels, width * channels, pixels.data() + ((static_cast<size_t>(by) * 4 + y) * level.Width + bx * 4) * channels);
				}
			}
		return pixels;
	}

	Image Encode(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t channels, bool color) {
		Image image;
		if (!pixels || width == 0 || height == 0 || (channels != 1 && channels != 4)) return image;

		Pixels level;
		level.Width = width;
		level.Height = height;
		level.Channels = channels;
		const size_t count = static_cast<size_t>(width) * height;
		if (color && channels == 1) {
			// BC4 has no sRGB form: a gray color image becomes RGB
			level.Channels = 4;
			level.Data.resize(count * 4);
			for (size_t i = 0; i < count; i++) {
				uint8_t* p = &level.Data[i * 4];
				p[0] = p[1] = p[2] = pixels[i];
				p[3] = 255;
			}
		}
		else level.Data.assign(pixels, pixels + count * channels);

		if (level.Channels == 1) image.Format = RHI::TextureFormat::BC4;
		else {
			bool opaque = true;
			for (size_t i = 3; i < level.Data.size() && opaque; i += 4) opaque = level.Data[i] == 255;
			if (color) image.Format = opaque ? RHI::TextureFormat::BC1_SRGB : RHI::TextureFormat::BC3_SRGB;
			else image.Format = opaque ? RHI::TextureFormat::BC1 : RHI::TextureFormat::BC3;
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
			if (i > 0) level = Downsample(level, color && level.Channels == 4);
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
