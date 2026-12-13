#pragma once

/**
 * @file SettingsAccess.h
 * @brief One option of the project settings by its path, for code that does not know the
 * struct behind it (scripts, the console): "Section.Field" or "Section.Group.Field".
 *
 *   "PostProcessPreferences.Exposure", "PostProcessPreferences.PathTracer.SamplesPerPixel",
 *   "Physics.Gravity", "Rendering.FrustumCulling"
 *
 * The paths are the keys the project file uses (SettingsFieldVisitor), so every option a
 * section lists is reachable without code here.
 */

#include <string>

namespace Lunex {

	// bool (0 / 1), int and float: one number; vectors: two to four; strings: text
	struct SettingValue {
		float Numbers[4]{};
		int Count = 0;      // 0: text
		std::string Text;
	};

	namespace SettingsAccess {

		// False when no option has that path
		bool Get(const std::string& path, SettingValue& out);
		// Writes the option and applies its section; false when no option has that path or the
		// value does not fit it (text for a number, two numbers for a vector of three...)
		bool Set(const std::string& path, const SettingValue& value);

	}

}
