#pragma once

/**
 * @file TerrainComponents.h
 * @brief A sculptable terrain: a heightfield (Terrain/Heightfield.h) that the TerrainSystem turns
 * into the entity's mesh. Sculpt mode of the editor paints it with brushes; a Geometry Nodes
 * component on the same entity takes that mesh as its input (presets: Terrain/TerrainPresets.h),
 * like a modifier on top of the sculpted ground.
 */

#include "Terrain/Heightfield.h"
#include "Terrain/TerrainEdit.h"
#include "Terrain/TerrainLayers.h"
#include "Terrain/TerrainMask.h"
#include "Terrain/TerrainMesh.h"

#include <vector>

namespace Lunex {

	struct TerrainComponent {
		Terrain::Heightfield Heights;
		Terrain::TerrainLayers Layers;   // what was sculpted apart (Heights holds the sum)
		Terrain::TerrainMask Mask;       // what the brushes leave alone
		// The mesh made from the heights. Copies share it: chunk meshes are never changed in place,
		// an edit makes new ones (runtime, not saved)
		Terrain::TerrainMesh Mesh;
		float Craters = 0.0f;            // how deep explosions dig in it: 0 nothing, 1 half of what they reach of it

		// What changed of it since the game started, in order (runtime, not saved)
		std::vector<Terrain::TerrainEdit> Edits;
		bool Follows = false;            // another machine decides how it changes (runtime)
	};

}
