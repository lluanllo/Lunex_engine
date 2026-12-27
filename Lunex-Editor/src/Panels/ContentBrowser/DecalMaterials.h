#pragma once

/**
 * @file DecalMaterials.h
 * @brief The materials for decals that come with the editor, as files of the project to change
 */

#include "Assets/Materials/DecalLooks.h"

#include <string>

namespace Lunex::DecalMaterials {

	// Its .lumat in Materials/Decals, made the first time. Relative to the assets; empty when it could not be written
	std::string OfProject(const DecalLooks::Look& look);

}
