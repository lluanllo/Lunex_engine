#pragma once

/**
 * @file Font.h
 * @brief A font ready to draw: the metrics of its glyphs and their signed distance atlas
 * (white, distance in alpha: 0.5 on the outline). Sizes are in em units (1 = the font size).
 * Fonts are shared through FontLibrary; FontAtlasBuilder makes their atlas.
 */

#include "Core/Core.h"
#include "Renderer/Texture.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace Lunex {

	struct FontGlyph {
		glm::vec2 PlaneMin{ 0.0f }, PlaneMax{ 0.0f };   // its quad around the pen on the baseline (y up)
		glm::vec2 UVMin{ 0.0f }, UVMax{ 0.0f };         // its rectangle in the atlas (UVMin at PlaneMin)
		float Advance = 0.0f;                           // to the next pen position
		bool Visible = false;                           // false: white space (only advances)
	};

	struct FontMetrics {
		float Ascent = 0.8f, Descent = -0.2f, LineGap = 0.0f;   // descent below the baseline: negative
		float LineHeight() const { return Ascent - Descent + LineGap; }
	};

	// What a font file turns into (no GPU objects: FontAtlasBuilder makes it, Font uploads it)
	struct FontAtlasData {
		uint32_t Width = 0, Height = 0;
		std::vector<uint32_t> Pixels;                   // RGBA8, row 0 at v = 0
		std::unordered_map<uint32_t, FontGlyph> Glyphs; // by code point
		std::unordered_map<uint64_t, float> Kerning;    // (first << 32 | second) -> extra advance
		FontMetrics Metrics;
	};

	class Font {
	public:
		explicit Font(FontAtlasData&& data);

		// From a TrueType / OpenType file; null when it cannot be read
		static Ref<Font> Load(const std::filesystem::path& path);

		// The glyph of a code point ('?' when the font or the atlas lacks it)
		const FontGlyph& GetGlyph(uint32_t codepoint) const;
		float GetKerning(uint32_t first, uint32_t second) const;
		const FontMetrics& GetMetrics() const { return m_Data.Metrics; }
		const Ref<Texture2D>& GetAtlas() const { return m_Atlas; }

	private:
		FontAtlasData m_Data;
		Ref<Texture2D> m_Atlas;
		FontGlyph m_Missing;
	};

}
