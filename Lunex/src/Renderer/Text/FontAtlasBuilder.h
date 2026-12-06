#pragma once

/**
 * @file FontAtlasBuilder.h
 * @brief Turns a font file into its glyphs and their signed distance atlas (stb_truetype):
 * Latin-1 (Spanish and the other western languages) and common typography marks.
 */

#include "Renderer/Text/Font.h"

#include <optional>
#include <vector>

namespace Lunex::FontAtlasBuilder {

	// Null when the bytes are not a font stb_truetype reads
	std::optional<FontAtlasData> Build(const std::vector<uint8_t>& fontFile);

}
