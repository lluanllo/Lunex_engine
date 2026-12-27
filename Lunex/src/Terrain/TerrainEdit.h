#pragma once

/**
 * @file TerrainEdit.h
 * @brief A change of the ground made while the game runs: a hole, a heap, a smoothed or a levelled place. Small and
 * exact, so that the machines of a multiplayer game end with the same ground.
 */

#include "Terrain/Heightfield.h"

namespace Lunex::Terrain {

	struct TerrainEdit {
		enum class Kind : uint8_t {
			Dig = 0,   // Amount: depth in the middle, with a rim around; negative, a mound
			Smooth,    // Amount: 0..1
			Level      // Amount: the height it takes
		};
		Kind What = Kind::Dig;
		glm::vec2 At{ 0.0f };      // local XZ
		float Radius = 1.0f;       // local units
		float Amount = 0.5f;
	};

	// False: it touches nothing
	bool ApplyEdit(Heightfield& heights, const TerrainEdit& edit);

}
