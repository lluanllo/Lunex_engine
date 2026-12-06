#include "stpch.h"
#include "Font.h"
#include "FontAtlasBuilder.h"

#include <fstream>
#include <iterator>

namespace Lunex {

	Font::Font(FontAtlasData&& data)
		: m_Data(std::move(data)) {
		m_Atlas = Texture2D::Create(m_Data.Width, m_Data.Height);
		m_Atlas->SetData(m_Data.Pixels.data(), static_cast<uint32_t>(m_Data.Pixels.size() * sizeof(uint32_t)));
		m_Data.Pixels.clear();   // on the GPU now
		m_Data.Pixels.shrink_to_fit();
		if (auto it = m_Data.Glyphs.find('?'); it != m_Data.Glyphs.end()) m_Missing = it->second;
	}

	Ref<Font> Font::Load(const std::filesystem::path& path) {
		std::ifstream in(path, std::ios::binary);
		if (!in) {
			LNX_LOG_WARN("Font {0}: file not found", path.string());
			return nullptr;
		}
		const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		std::optional<FontAtlasData> data = FontAtlasBuilder::Build(bytes);
		if (!data) {
			LNX_LOG_WARN("Font {0}: not a TrueType / OpenType font", path.string());
			return nullptr;
		}
		return CreateRef<Font>(std::move(*data));
	}

	const FontGlyph& Font::GetGlyph(uint32_t codepoint) const {
		const auto it = m_Data.Glyphs.find(codepoint);
		return it != m_Data.Glyphs.end() ? it->second : m_Missing;
	}

	float Font::GetKerning(uint32_t first, uint32_t second) const {
		if (m_Data.Kerning.empty()) return 0.0f;
		const auto it = m_Data.Kerning.find((static_cast<uint64_t>(first) << 32) | second);
		return it != m_Data.Kerning.end() ? it->second : 0.0f;
	}

}
