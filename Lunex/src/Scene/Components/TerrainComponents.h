#pragma once

/**
 * @file TerrainComponents.h
 * @brief A sculptable terrain: a heightfield (Terrain/Heightfield.h) that the TerrainSystem turns
 * into the entity's mesh. Sculpt mode of the editor paints it with brushes; a Geometry Nodes
 * component on the same entity takes that mesh as its input (presets: Terrain/TerrainPresets.h),
 * like a modifier on top of the sculpted ground.
 */

#include "Terrain/Heightfield.h"
#include "Terrain/TerrainMesh.h"

namespace Lunex {

	struct TerrainComponent {
		Terrain::Heightfield Heights;
		// The mesh made from the heights. Copies share it: chunk meshes are never changed in place,
		// an edit makes new ones (runtime, not saved)
		Terrain::TerrainMesh Mesh;
	};

}
