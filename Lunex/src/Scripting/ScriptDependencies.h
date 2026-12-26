#pragma once

/**
 * @file ScriptDependencies.h
 * @brief What a script is built from: its sources and the headers they include.
 */

#include <filesystem>
#include <vector>

namespace Lunex::ScriptBuild {

	// The newest write time of the script, the extra sources and the headers they include (at any
	// depth). Cheap to poll: a file is read again only when it changes
	std::filesystem::file_time_type NewestSourceTime(const std::filesystem::path& scriptFile,
		const std::vector<std::filesystem::path>& extraSources = {});

}
