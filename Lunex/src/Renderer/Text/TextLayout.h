#pragma once

/**
 * @file TextLayout.h
 * @brief Places the glyphs of a UTF-8 text: lines (line breaks, wrap at a width), alignment,
 * kerning. The result is a list of quads in the text's own plane, ready for Renderer2D.
 */

#include "Renderer/Text/Font.h"

#include <glm/glm.hpp>

#include <string_view>
#include <vector>

namespace Lunex {

	enum class TextAlign { Left = 0, Center = 1, Right = 2 };

	struct TextLayoutSettings {
		float Size = 1.0f;          // em height, in the units of the plane
		float LineSpacing = 1.0f;   // times the font's line height
		float MaxWidth = 0.0f;      // wrap width (0 = lines break only at line breaks)
		TextAlign Align = TextAlign::Center;
	};

	struct TextQuad {
		glm::vec2 Min, Max;         // corners in the plane (y up)
		glm::vec2 UVMin, UVMax;     // atlas coordinates at Min and Max
	};

	// The whole block is centered on the origin; Align places the lines inside it
	std::vector<TextQuad> LayoutText(const Font& font, std::string_view utf8, const TextLayoutSettings& settings);

	// Code points of a UTF-8 text (malformed bytes become U+FFFD)
	std::vector<uint32_t> DecodeUtf8(std::string_view utf8);

}
