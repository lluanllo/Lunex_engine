#include "stpch.h"
#include "FontLibrary.h"

namespace Lunex::FontLibrary {

	namespace {
		constexpr const char* kDefaultFont = "assets/Fonts/Inter/Inter-Regular.ttf";

		// Failed files stay as null (not read again every frame)
		std::unordered_map<std::string, Ref<Font>>& Fonts() {
			static std::unordered_map<std::string, Ref<Font>> s_Fonts;
			return s_Fonts;
		}

		Ref<Font> Find(const std::filesystem::path& path) {
			const std::string key = path.lexically_normal().generic_string();
			auto& fonts = Fonts();
			auto it = fonts.find(key);
			if (it == fonts.end()) it = fonts.emplace(key, Font::Load(path)).first;
			return it->second;
		}
	}

	Ref<Font> GetDefault() {
		return Find(kDefaultFont);
	}

	Ref<Font> Get(const std::filesystem::path& path) {
		if (path.empty()) return GetDefault();
		Ref<Font> font = Find(path);
		return font ? font : GetDefault();
	}

	void Clear() {
		Fonts().clear();
	}

}
