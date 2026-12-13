#pragma once

#include "Core/Core.h"
#include "KeyMap.h"

#include <filesystem>
#include <set>
#include <string>

namespace Lunex {

	/**
	 * InputConfig - The user's key bindings on disk (YAML)
	 *
	 * Besides the bindings it keeps the actions the user left without keys on purpose, so their
	 * default keys do not come back on the next start.
	 */
	struct InputBindingsFile {
		KeyMap Bindings;
		std::set<std::string> Unbound;
	};

	class InputConfig {
	public:
		static bool Save(const KeyMap& keyMap, const std::set<std::string>& unbound, const std::filesystem::path& filepath);
		static bool Load(InputBindingsFile& file, const std::filesystem::path& filepath);

		// Editor-wide bindings (assets/InputConfigs, next to the editor)
		static std::filesystem::path GetEditorConfigPath();
	};

} // namespace Lunex
