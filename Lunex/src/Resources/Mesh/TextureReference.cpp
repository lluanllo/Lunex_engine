#include "stpch.h"
#include "TextureReference.h"

#include <algorithm>
#include <filesystem>

namespace Lunex::TextureReference {

	std::string Find(const std::string& modelDirectory, const std::string& reference) {
		if (reference.empty() || reference[0] == '*') return {};
		std::string slashes = reference;
		std::replace(slashes.begin(), slashes.end(), '\\', '/');
		const std::string name = std::filesystem::path(slashes).filename().string();
		const std::string candidates[] = {
			modelDirectory + "/" + reference,
			modelDirectory + "/" + slashes,
			// Name only: next to the model, or in the folders where packs of models keep their images
			modelDirectory + "/" + name,
			modelDirectory + "/textures/" + name,
			modelDirectory + "/maps/" + name,
			modelDirectory + "/../textures/" + name,
		};
		std::error_code error;
		for (const std::string& candidate : candidates)
			if (std::filesystem::is_regular_file(candidate, error)) return candidate;
		return {};
	}

}
