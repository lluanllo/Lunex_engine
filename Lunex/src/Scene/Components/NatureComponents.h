#pragma once

/**
 * @file NatureComponents.h
 * @brief A plant, a rock, a crystal... made with the Nature tool.
 */

#include "Core/Core.h"

#include <cstdint>
#include <string>

namespace Lunex::Nature { struct Grown; }

namespace Lunex {

	// Shows a .lunature through the entity's MeshComponent (NatureSystem). Entities with the same file and variation share
	// one mesh
	struct NatureComponent {
		std::string Recipe;          // .lunature, relative to the asset directory when possible
		int Variation = 0;           // another one of its kind for each number
		float Wind = 1.0f;           // times what the air moves it (0: still)

		Ref<Nature::Grown> Shown;    // runtime, not saved
		bool Missing = false;        // runtime: there is no such file
	};

}
