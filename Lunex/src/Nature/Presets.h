#pragma once

/**
 * @file Presets.h
 * @brief Things of nature ready to start from. They are recipes like any other: every part of them can be changed.
 */

#include "Recipe.h"

#include <span>

namespace Lunex::Nature {

	struct Preset {
		const char* Group;
		const char* Name;
		const char* Help;
		void (*Fill)(Recipe& r);

		Recipe Make() const { Recipe r; Fill(r); return r; }
	};
	std::span<const Preset> Presets();
	const Preset* FindPreset(const std::string& name);

}
