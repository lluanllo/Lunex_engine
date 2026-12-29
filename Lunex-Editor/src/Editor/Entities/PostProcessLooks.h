#pragma once

/**
 * @file PostProcessLooks.h
 * @brief Looks to start a Post Process Zone from: a cave, a dream, an old film...
 */

#include "Renderer/PostProcess/PostProcessZones.h"

#include <vector>

namespace Lunex::PostProcessLooks {

	struct Look {
		const char* Name;
		const char* Help;
		std::vector<PostProcessOverride> Values;
	};

	const std::vector<Look>& All();

}
