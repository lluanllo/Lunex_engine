#pragma once

/**
 * @file ShadowLod.h
 * @brief Coarse triangles of a mesh for shadow maps (OpenGL and Vulkan). The vertices are clustered on
 * a grid: each cell keeps one of its own vertices (bone weights and all, so skinned meshes still work)
 * and the triangles that collapse are dropped. A shadow map draws them instead of the mesh when a cell
 * is no larger than a couple of its texels: the depths it stores barely change, the vertex work does.
 */

#include "Resources/Mesh/Mesh.h"

#include <cstdint>
#include <vector>

namespace Lunex {

	struct ShadowLod {
		std::vector<uint32_t> Indices;   // into the mesh's own vertices
		float Cell = 0.0f;               // size of a cell (mesh units): the most a vertex moved
	};

	// Empty when the mesh is small or the grid removes little of it
	ShadowLod BuildShadowLod(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);

	// Largest scale of a model matrix (what a mesh unit becomes in the world)
	float ModelScale(const glm::mat4& model);

	// Whether a shadow map whose texels are `texel` wide (world) at the object can take its coarse
	// triangles (`cell`: ShadowLod::Cell, 0 = none; `scale`: ModelScale)
	inline bool UseShadowLod(float cell, float scale, float texel) {
		return cell > 0.0f && cell * scale <= 2.0f * texel;
	}

}
