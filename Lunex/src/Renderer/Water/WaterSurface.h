#pragma once

/**
 * @file WaterSurface.h
 * @brief What the renderers draw of a body of water: a sheet of vertices in lines, and how it looks. WaterSystem fills
 * it; the shaders read both as they are (assets/shaders/shared/water.glsl).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	class Scene;

	struct WaterVertex {
		glm::vec4 Position{ 0.0f };   // world, foam
		glm::vec4 Flow{ 0.0f };       // m/s across and along, metres from its start, how deep it is there
	};

	// (blocks of four floats)
	struct WaterLook {
		glm::vec4 Color{ 0.0f };      // of what floats in it, linear; w: metres until nothing is seen through it
		glm::vec4 Foam{ 0.0f };       // color, amount
		glm::vec4 Ripples{ 0.0f };    // how steep, their size in metres, how fast they change, roughness
		glm::vec4 More{ 0.0f };       // seconds, refraction, metres of a cell across, reflections
		glm::ivec4 Grid{ 0 };         // vertices in a line, lines, 1 = a tube 3 = a river, entity
	};

	struct WaterSurface {
		WaterLook Look;
		std::vector<WaterVertex> Vertices;
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };
		uint64_t Version = 0;         // changes with the vertices
		uint64_t Id = 0;              // never the same for two of them

		uint32_t DrawCount() const { return Look.Grid.x < 2 || Look.Grid.y < 2 ? 0u : static_cast<uint32_t>((Look.Grid.x - 1) * (Look.Grid.y - 1) * 6); }
	};

	// Those of a scene that are seen
	std::vector<const WaterSurface*> WaterSurfacesOf(Scene& scene);
	// The one that a point is under, null if it is out of all of them
	const WaterSurface* WaterSurfaceAround(Scene& scene, const glm::vec3& point);

}
