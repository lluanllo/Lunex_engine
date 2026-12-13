#pragma once

/**
 * @file TerrainBake.h
 * @brief Blender's "Apply" for a terrain's geometry nodes: the surface they made becomes the
 * heights, so it can be sculpted further. Each sample takes the height of the highest triangle
 * above it (triangles drawn from above onto the grid, heights interpolated across them).
 */

namespace Lunex { class Model; }

namespace Lunex::Terrain {

	class Heightfield;

	// Samples no triangle covers keep their height. False when the model covers none
	bool BakeModel(Heightfield& heights, const Model& model);

}
