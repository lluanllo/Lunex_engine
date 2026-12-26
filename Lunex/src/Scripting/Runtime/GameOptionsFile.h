#pragma once

/**
 * @file GameOptionsFile.h
 * @brief The text of a player's options file (GameOptions.h): options by path, numbers or text.
 */

#include "Project/Settings/SettingsAccess.h"

#include <map>
#include <string>

namespace Lunex::GameOptionsFile {

	using Options = std::map<std::string, SettingValue>;

	std::string Write(const Options& options);
	// False and a reason when the text is no options file. An option that cannot be read (no number,
	// too many) is left out: the others still count
	bool Read(const std::string& text, Options& out, std::string& error);

}
