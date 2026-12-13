#pragma once

/**
 * @file TerrainPresets.h
 * @brief Ready-made landscapes, like Blender's A.N.T. Landscape add-on, made of geometry nodes:
 * each one is a .lugeo graph that takes the sculpted terrain as its input and adds its shape on
 * top (hills, ridged mountains, dunes, mesas, an island, a volcano, craters, plateaus), then the
 * options every terrain has: subdivisions, decimation, triangulation.
 *
 * The graph is written into the project, so it can be opened and changed in the Geometry Nodes
 * editor like any other; its Group Inputs (height, size, seed...) are set per entity.
 */

#include "Core/Core.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::GeometryNodes { class GeometryNodesAsset; }

namespace Lunex::Terrain {

	struct TerrainPreset {
		const char* Name;
		const char* Description;
	};

	namespace Presets {

		const std::vector<TerrainPreset>& All();
		// File name of a preset's graph (in the project's Terrains folder)
		std::string FileName(const std::string& preset);
		// Writes the preset's graph to `path` (replacing what was there); null when the name is unknown
		Ref<GeometryNodes::GeometryNodesAsset> Create(const std::string& preset, const std::filesystem::path& path);

	}

}
