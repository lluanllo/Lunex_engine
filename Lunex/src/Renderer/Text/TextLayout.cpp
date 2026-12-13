#include "stpch.h"
#include "TextLayout.h"

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr size_t kNone = static_cast<size_t>(-1);

		struct Line {
			size_t Begin = 0, End = 0;   // code points [Begin, End)
			float Width = 0.0f;          // em, without the spaces at its end
		};

		bool IsBreak(uint32_t c) { return c == ' '; }

		// Advance of code point i on a line that starts at `begin` (kerning with the one before)
		float AdvanceAt(const Font& font, const std::vector<uint32_t>& text, size_t i, size_t begin) {
			const float kerning = i > begin ? font.GetKerning(text[i - 1], text[i]) : 0.0f;
			return kerning + font.GetGlyph(text[i]).Advance;
		}

		float Measure(const Font& font, const std::vector<uint32_t>& text, size_t begin, size_t end) {
			while (end > begin && IsBreak(text[end - 1])) end--;
			float width = 0.0f;
			for (size_t i = begin; i < end; i++) width += AdvanceAt(font, text, i, begin);
			return width;
		}

		// Lines at the line breaks, and where a word would go past `maxWidth` (em, 0 = no wrap):
		// at the last space before it, or inside a word longer than the width
		std::vector<Line> BreakLines(const Font& font, const std::vector<uint32_t>& text, float maxWidth) {
			std::vector<Line> lines;
			size_t begin = 0, lastBreak = kNone;
			float x = 0.0f;
			for (size_t i = 0; i <= text.size(); i++) {
				if (i == text.size() || text[i] == '\n') {
					lines.push_back({ begin, i });
					begin = i + 1;
					x = 0.0f;
					lastBreak = kNone;
					continue;
				}
				const float advance = AdvanceAt(font, text, i, begin);
				if (maxWidth > 0.0f && !IsBreak(text[i]) && i > begin && x + advance > maxWidth) {
					const size_t end = lastBreak != kNone ? lastBreak : i;
					lines.push_back({ begin, end });
					begin = lastBreak != kNone ? lastBreak + 1 : i;
					lastBreak = kNone;
					x = 0.0f;
					for (size_t j = begin; j < i; j++) x += AdvanceAt(font, text, j, begin);
					x += AdvanceAt(font, text, i, begin);
				}
				else {
					x += advance;
				}
				if (IsBreak(text[i])) lastBreak = i;
			}
			for (Line& line : lines) line.Width = Measure(font, text, line.Begin, line.End);
			return lines;
		}
	}

	std::vector<uint32_t> DecodeUtf8(std::string_view utf8) {
		std::vector<uint32_t> out;
		out.reserve(utf8.size());
		for (size_t i = 0; i < utf8.size();) {
			const uint8_t lead = static_cast<uint8_t>(utf8[i]);
			const int extra = lead < 0x80 ? 0 : (lead >> 5) == 0x6 ? 1 : (lead >> 4) == 0xE ? 2 : (lead >> 3) == 0x1E ? 3 : -1;
			if (extra < 0 || i + extra >= utf8.size()) { out.push_back(0xFFFD); i++; continue; }
			uint32_t cp = extra == 0 ? lead : lead & (0x3Fu >> extra);
			bool valid = true;
			for (int k = 1; k <= extra && valid; k++) {
				const uint8_t next = static_cast<uint8_t>(utf8[i + k]);
				valid = (next & 0xC0) == 0x80;
				cp = (cp << 6) | (next & 0x3F);
			}
			if (!valid) { out.push_back(0xFFFD); i++; continue; }
			out.push_back(cp);
			i += extra + 1;
		}
		return out;
	}

	std::vector<TextQuad> LayoutText(const Font& font, std::string_view utf8, const TextLayoutSettings& settings) {
		std::vector<uint32_t> text = DecodeUtf8(utf8);
		text.erase(std::remove(text.begin(), text.end(), uint32_t('\r')), text.end());
		std::replace(text.begin(), text.end(), uint32_t('\t'), uint32_t(' '));
		std::vector<TextQuad> quads;
		const float size = settings.Size;
		if (text.empty() || size <= 0.0f) return quads;

		const float maxWidth = settings.MaxWidth > 0.0f ? settings.MaxWidth / size : 0.0f;
		const std::vector<Line> lines = BreakLines(font, text, maxWidth);
		float blockWidth = maxWidth;
		for (const Line& line : lines) blockWidth = std::max(blockWidth, line.Width);

		const FontMetrics& metrics = font.GetMetrics();
		const float lineStep = metrics.LineHeight() * settings.LineSpacing;
		const float blockHeight = metrics.Ascent - metrics.Descent + (lines.size() - 1) * lineStep;
		float baseline = blockHeight * 0.5f - metrics.Ascent;
		quads.reserve(text.size());
		for (const Line& line : lines) {
			float x = settings.Align == TextAlign::Left ? -blockWidth * 0.5f
				: settings.Align == TextAlign::Right ? blockWidth * 0.5f - line.Width
				: -line.Width * 0.5f;
			for (size_t i = line.Begin; i < line.End; i++) {
				if (i > line.Begin) x += font.GetKerning(text[i - 1], text[i]);
				const FontGlyph& glyph = font.GetGlyph(text[i]);
				if (glyph.Visible) {
					const glm::vec2 pen(x, baseline);
					quads.push_back({ (pen + glyph.PlaneMin) * size, (pen + glyph.PlaneMax) * size, glyph.UVMin, glyph.UVMax });
				}
				x += glyph.Advance;
			}
			baseline -= lineStep;
		}
		return quads;
	}

}
