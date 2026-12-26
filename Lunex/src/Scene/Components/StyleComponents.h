#pragma once

/**
 * @file StyleComponents.h
 * @brief How the image of a scene is drawn when it is not the engine's own look: a lighting shader and effects over the
 * image, written by the user (.lushader, Renderer/Style). The first one that is on and not hidden counts.
 */

#include "Renderer/Style/ShaderUse.h"

#include <vector>

namespace Lunex {

	struct RenderStyleComponent {
		bool Enabled = true;
		ShaderUse Lighting;                 // empty: the light of the engine
		std::vector<ShaderUse> Effects;     // one after another

		RenderStyleComponent() = default;
		RenderStyleComponent(const RenderStyleComponent&) = default;
	};

}
