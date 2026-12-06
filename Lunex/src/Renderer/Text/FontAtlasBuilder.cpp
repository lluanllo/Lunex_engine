#include "stpch.h"
#include "FontAtlasBuilder.h"

// stb_truetype as shipped with Dear ImGui, compiled here with internal linkage (ImGui keeps its own copy)
#pragma warning(push, 0)
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>
#pragma warning(pop)

#include <algorithm>

namespace Lunex::FontAtlasBuilder {

	namespace {
		constexpr float kPixelsPerEm = 48.0f;   // atlas resolution of the glyphs
		constexpr int kPadding = 5;             // pixels of distance around each glyph (the outline's softness range)
		constexpr uint32_t kAtlasWidth = 1024;

		// ASCII, Latin-1 (accents, ñ, ¿ ¡) and the usual typography marks (dashes, quotes, bullet, ellipsis, euro)
		std::vector<uint32_t> Charset() {
			std::vector<uint32_t> codepoints;
			for (uint32_t c = 32; c < 127; c++) codepoints.push_back(c);
			for (uint32_t c = 160; c < 256; c++) codepoints.push_back(c);
			for (uint32_t c : { 0x2013u, 0x2014u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du, 0x2022u, 0x2026u, 0x20ACu }) codepoints.push_back(c);
			return codepoints;
		}

		struct GlyphBitmap {
			uint32_t Codepoint = 0;
			unsigned char* Pixels = nullptr;   // signed distance, 128 on the outline
			int Width = 0, Height = 0, OffsetX = 0, OffsetY = 0;
			uint32_t X = 0, Y = 0;             // place in the atlas
		};

		uint32_t NextPowerOfTwo(uint32_t v) {
			uint32_t p = 1;
			while (p < v) p <<= 1;
			return p;
		}

		// Rows of glyphs, tallest first; returns the atlas height
		uint32_t Pack(std::vector<GlyphBitmap>& bitmaps) {
			std::sort(bitmaps.begin(), bitmaps.end(), [](const GlyphBitmap& a, const GlyphBitmap& b) { return a.Height > b.Height; });
			uint32_t x = 1, y = 1, row = 0;
			for (GlyphBitmap& b : bitmaps) {
				if (x + b.Width + 1 > kAtlasWidth) { x = 1; y += row + 1; row = 0; }
				b.X = x;
				b.Y = y;
				x += b.Width + 1;
				row = std::max(row, static_cast<uint32_t>(b.Height));
			}
			return NextPowerOfTwo(y + row + 1);
		}

		void ReadKerning(const stbtt_fontinfo& info, const std::vector<std::pair<uint32_t, int>>& glyphs, float toEm, FontAtlasData& data) {
			if (!info.kern && !info.gpos) return;
			for (const auto& [first, a] : glyphs)
				for (const auto& [second, b] : glyphs)
					if (const int k = stbtt_GetGlyphKernAdvance(&info, a, b))
						data.Kerning[(static_cast<uint64_t>(first) << 32) | second] = k * toEm;
		}
	}

	std::optional<FontAtlasData> Build(const std::vector<uint8_t>& fontFile) {
		if (fontFile.empty()) return std::nullopt;
		stbtt_fontinfo info{};
		const int offset = stbtt_GetFontOffsetForIndex(fontFile.data(), 0);
		if (offset < 0 || !stbtt_InitFont(&info, fontFile.data(), offset)) return std::nullopt;

		const float toEm = stbtt_ScaleForMappingEmToPixels(&info, 1.0f);
		const float scale = stbtt_ScaleForMappingEmToPixels(&info, kPixelsPerEm);
		FontAtlasData data;
		int ascent = 0, descent = 0, lineGap = 0;
		stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
		data.Metrics = { ascent * toEm, descent * toEm, lineGap * toEm };

		std::vector<GlyphBitmap> bitmaps;
		std::vector<std::pair<uint32_t, int>> glyphs;
		for (uint32_t cp : Charset()) {
			const int glyph = stbtt_FindGlyphIndex(&info, static_cast<int>(cp));
			if (glyph == 0) continue;
			int advance = 0, bearing = 0;
			stbtt_GetGlyphHMetrics(&info, glyph, &advance, &bearing);
			data.Glyphs[cp].Advance = advance * toEm;
			glyphs.emplace_back(cp, glyph);
			GlyphBitmap b;
			b.Codepoint = cp;
			b.Pixels = stbtt_GetGlyphSDF(&info, scale, glyph, kPadding, 128, 128.0f / kPadding, &b.Width, &b.Height, &b.OffsetX, &b.OffsetY);
			if (b.Pixels) bitmaps.push_back(b);
		}
		if (glyphs.empty()) return std::nullopt;

		data.Width = kAtlasWidth;
		data.Height = Pack(bitmaps);
		data.Pixels.assign(static_cast<size_t>(data.Width) * data.Height, 0x00FFFFFFu);   // white, distance in alpha
		const glm::vec2 atlas(data.Width, data.Height);
		for (const GlyphBitmap& b : bitmaps) {
			for (int row = 0; row < b.Height; row++)
				for (int col = 0; col < b.Width; col++) {
					const uint32_t distance = b.Pixels[row * b.Width + col];
					data.Pixels[static_cast<size_t>(b.Y + row) * data.Width + b.X + col] = 0x00FFFFFFu | (distance << 24);
				}
			stbtt_FreeSDF(b.Pixels, nullptr);
			// The bitmap's rows go down from its top (OffsetY above the baseline: negative)
			FontGlyph& g = data.Glyphs[b.Codepoint];
			g.PlaneMin = glm::vec2(b.OffsetX, -(b.OffsetY + b.Height)) / kPixelsPerEm;
			g.PlaneMax = glm::vec2(b.OffsetX + b.Width, -b.OffsetY) / kPixelsPerEm;
			g.UVMin = glm::vec2(b.X, b.Y + b.Height) / atlas;
			g.UVMax = glm::vec2(b.X + b.Width, b.Y) / atlas;
			g.Visible = true;
		}
		ReadKerning(info, glyphs, toEm, data);
		return data;
	}

}
