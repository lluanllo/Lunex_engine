#pragma once

/**
 * @file SceneCost.h
 * @brief What the content of a scene asks of the graphics card: its models, textures and lights,
 * each with the entities that use it. Counted from the scene, not measured: it says where to look,
 * the Stats panel says how many milliseconds a pass takes.
 */

#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {

	struct SceneCost {
		struct Model {
			std::string Name;
			uint64_t Triangles = 0;      // of one copy
			uint32_t Submeshes = 0;      // draw calls of one copy, for the camera and for each shadow that sees it
			uint64_t Bytes = 0;          // vertices and indices
			bool Skinned = false;
			std::vector<Entity> Users;

			uint64_t TotalTriangles() const { return Triangles * Users.size(); }
			uint64_t TotalDraws() const { return static_cast<uint64_t>(Submeshes) * Users.size(); }
		};
		struct Image {
			std::string Name, Path;
			uint32_t Width = 0, Height = 0;
			bool Compressed = false;
			uint64_t Bytes = 0;
			std::vector<Entity> Users;
		};
		struct Light {
			std::string Name, Kind;
			float Range = 0.0f;
			uint32_t ShadowMaps = 0;     // drawn for it: 0 without shadows, 1 a spot, 6 a point, one per cascade the sun
			Entity Owner;
		};

		std::vector<Model> Models;
		std::vector<Image> Images;
		std::vector<Light> Lights;
		uint64_t Triangles = 0, Draws = 0, ModelBytes = 0, ImageBytes = 0;
		uint32_t LocalShadowMaps = 0;
		std::vector<std::string> Advice;

		static SceneCost Count(Scene& scene);
	};

}
