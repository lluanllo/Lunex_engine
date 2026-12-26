#pragma once

/**
 * @file SurfaceField.h
 * @brief Chooses a surface (grass, wood, metal...): the usual ones in a list, or any other name typed in it
 */

#include <string>

namespace Lunex::UI {

	// `none`: what it says with no surface. True when it changed
	bool SurfaceField(const char* id, std::string& surface, const char* none, float width);

}
