#include "stpch.h"
#include "TextureReference.h"

#include <algorithm>
#include <filesystem>

namespace Lunex::TextureReference {

	std::string Find(const std::string& modelDirectory, const std::string& reference) {
		if (reference.empty() || reference[0] == '*') return {};
		std::string slashes = reference;
		std::replace(slashes.begin(), slashes.end(), '\\', '/');
		const std::string candidates[] = {
			modelDirectory + "/" + reference,
			modelDirectory + "/" + slashes,
			modelDirectory + "/" + std::filesystem::path(slashes).filename().string(),   // name only
		};
		std::error_code error;
		for (const std::string& candidate : candidates)
			if (std::filesystem::is_regular_file(candidate, error)) return candidate;
		return {};
	}

}
