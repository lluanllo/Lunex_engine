#include "stpch.h"
#include "BoneNames.h"

namespace Lunex::Anim {

	std::string MirrorBoneName(const std::string& name) {
		static const std::pair<const char*, const char*> kWords[] = { { "Left", "Right" }, { "left", "right" }, { "LEFT", "RIGHT" } };
		for (const auto& [a, b] : kWords) {
			for (int side = 0; side < 2; side++) {
				const std::string from = side ? b : a, to = side ? a : b;
				const size_t at = name.find(from);
				if (at != std::string::npos) return name.substr(0, at) + to + name.substr(at + from.size());
			}
		}
		static const std::pair<const char*, const char*> kSuffixes[] = { { ".L", ".R" }, { ".l", ".r" }, { "_L", "_R" }, { "_l", "_r" }, { "-L", "-R" } };
		for (const auto& [a, b] : kSuffixes) {
			const std::string sa = a, sb = b;
			// At the end, or before a number suffix (".L.001")
			for (int side = 0; side < 2; side++) {
				const std::string& from = side ? sb : sa;
				const std::string& to = side ? sa : sb;
				const size_t at = name.rfind(from);
				if (at == std::string::npos || at == 0) continue;
				const size_t after = at + from.size();
				if (after == name.size() || name[after] == '.' || name[after] == '_') return name.substr(0, at) + to + name.substr(after);
			}
		}
		static const std::pair<const char*, const char*> kPrefixes[] = { { "L_", "R_" }, { "l_", "r_" }, { "L.", "R." } };
		for (const auto& [a, b] : kPrefixes) {
			if (name.rfind(a, 0) == 0) return b + name.substr(2);
			if (name.rfind(b, 0) == 0) return a + name.substr(2);
		}
		return name;
	}
}
