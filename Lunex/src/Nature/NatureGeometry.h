#pragma once

/**
 * @file NatureGeometry.h
 * @brief A .lunature for the geometry nodes: its mesh, with everything the nodes of its materials need, and those materials
 * by a name that says of which part they are ("Nature/Oak.lunature#3" and "...#3i" for its cuts).
 */

#include "Core/Core.h"
#include "Geometry/Data/GeometrySet.h"

#include <cstdint>
#include <memory>
#include <string>

namespace Lunex { class MaterialAsset; }

namespace Lunex::Nature {

	bool IsRecipe(const std::string& path);
	// Changes when its file does; 0 without one
	uint64_t VersionOf(const std::string& path);
	// Opens the 3D models it is made with. Main thread, before a worker asks for its geometry
	void OpenModelsOf(const std::string& path);
	// Any thread. The last ones made are kept. Null: there is no such file. Without the models that nobody opened
	std::shared_ptr<const Geo::GeometrySet> GeometryOf(const std::string& path, int variation, float size, float detail);

	bool IsLook(const std::string& material);
	// The same one for all that ask while somebody has it. Graphics thread
	Ref<MaterialAsset> LookAt(const std::string& material);

}
