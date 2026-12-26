#pragma once

/**
 * @file TerrainActions.h
 * @brief What the editor does to terrains from menus and the inspector: create one, give it a
 * landscape preset (its geometry nodes graph, written into the project's Terrains folder the
 * first time), apply the nodes into the sculpted heights, change the resolution.
 */

#include "Scene/Entity.h"

#include <string>

namespace Lunex {

	class Scene;

	namespace TerrainActions {

		// A flat terrain with its mesh and material
		Entity Create(Scene& scene, const std::string& name);
		// Gives the terrain a preset's geometry nodes (its own values start from the preset's)
		bool ApplyPreset(Entity terrain, const std::string& preset);
		// The surface the geometry nodes made becomes the heights; the nodes go away (Blender: Apply)
		bool ApplyNodes(Entity terrain);
		// Digs the bed of a lake or a river into the terrains under it. False: there are none, or it is not measured yet
		bool DigWaterBed(Entity water);
		// Samples per side (heights resampled)
		void SetResolution(Entity terrain, uint32_t resolution);

	}

}
