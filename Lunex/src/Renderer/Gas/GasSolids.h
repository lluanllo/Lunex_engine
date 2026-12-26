#pragma once

/**
 * @file GasSolids.h
 * @brief The meshes that stand in the way of a gas domain, as one bit per cell of its grid. Runs in a worker thread
 * (no graphics API).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	class Model;

	struct GasSolidMesh {
		const Model* Source = nullptr;
		glm::mat4 ToCells{ 1.0f };     // from the mesh to positions in cells
	};

	// Whether the triangle touches the cube of side 1 whose lower corner is `cell`
	bool TriangleTouchesCell(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::ivec3& cell);

	// Every cell a triangle touches: 32 cells per element, x first
	void AddSolidTriangle(std::vector<uint32_t>& bits, const glm::ivec3& cells, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c);
	std::vector<uint32_t> VoxelizeSolids(const std::vector<GasSolidMesh>& meshes, const glm::ivec3& cells);

}
