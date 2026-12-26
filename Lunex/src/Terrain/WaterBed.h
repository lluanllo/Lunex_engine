#pragma once

/**
 * @file WaterBed.h
 * @brief Digs the bed of a lake or a river into a terrain, with banks round it: where the ground is lower than the water
 * the banks are raised, so that nothing hangs in the air.
 */

#include "Terrain/Heightfield.h"

namespace Lunex { class WaterShape; }

namespace Lunex::Terrain {

	// `place`: of the terrain in the world. What it changed (empty: the water is not over it)
	SampleRect DigWaterBed(Heightfield& heights, const glm::mat4& place, const WaterShape& water, float depth);

}
