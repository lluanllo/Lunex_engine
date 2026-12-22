#pragma once

/**
 * @file GameOptions.h
 * @brief The options a player keeps between runs: the video, audio and control choices of a game.
 *
 * What a game changes with GameSettings lasts until its scene ends. Save() keeps an option for good:
 * its value goes to Options.yaml in the game's save folder, apart from the save slots, and the next
 * run starts with it. Any option GameSettings can set works, and also "User.<anything>": values of
 * the game's own (mouse sensitivity, volumes, language).
 *
 * In the editor the same file is used, on top of the project's settings and only while playing.
 */

#include "Project/Settings/SettingsAccess.h"

#include <string>

namespace Lunex::GameOptions {

	// A game starts: forgets the values of the last one and reads the file (`ignoreFile`: as if there were none)
	void Begin(bool ignoreFile = false);
	// Puts the saved options into the settings; how many
	int Apply();

	// Keeps the value the option has now
	bool Save(const std::string& path);
	// Back to the value the game started with, and out of the file
	bool Reset(const std::string& path);
	void ResetAll();
	bool IsSaved(const std::string& path);

	// "User.<name>": false when it has no value
	bool OwnsUser(const std::string& path);
	bool GetUser(const std::string& path, SettingValue& out);
	bool SetUser(const std::string& path, const SettingValue& value);

}
