#pragma once

/**
 * @file Solid.h
 * @brief A 3D model of the project as a part of a thing of nature: its triangles, by material, and lighter ones for when
 * there are many of it
 */

#include "Core/Core.h"
#include "Resources/Mesh/VertexData.h"

#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

namespace Lunex { class MaterialAsset; }

namespace Lunex::Nature {

	struct Solid {
		struct Slot {
			std::vector<Vertex> Vertices;
			std::vector<std::vector<uint32_t>> Levels;   // finest first; at least one
			Ref<MaterialAsset> Material;                 // null: it brought none
		};
		std::vector<Slot> Slots;
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };
		size_t Triangles = 0;                            // of the finest

		float Height() const { return Max.y - Min.y > 1e-5f ? Max.y - Min.y : 1.0f; }
	};

	// Reads a .lumesh with its materials and keeps it until the file changes. Main thread. Null: there is none
	std::shared_ptr<const Solid> OpenSolid(const std::string& path);
	// One that was opened before. Any thread (both are in Parts/Placed.cpp)
	std::shared_ptr<const Solid> FindSolid(const std::string& path);
	void KeepSolid(const std::string& path, std::shared_ptr<const Solid> solid);

}
