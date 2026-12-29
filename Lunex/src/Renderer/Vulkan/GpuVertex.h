#pragma once

/**
 * @file GpuVertex.h
 * @brief A vertex of a mesh as the Vulkan renderer keeps it on the graphics card: what Vertex has, in 52 bytes instead of
 * 84. shaders/vulkan/shared/vertex.glsl reads it.
 */

#include "Resources/Mesh/VertexData.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	struct GpuVertex {
		glm::vec3 Position;
		uint32_t Normal[2];      // three signed 16 bit parts of 1: shorter than 1 stays shorter
		uint32_t Tangent;        // three signed 10 bit parts of 1
		uint32_t Bitangent;
		glm::vec2 TexCoords;
		glm::vec2 TexCoords1;
		uint32_t Color[2];       // four half floats
	};
	static_assert(sizeof(GpuVertex) == 52, "shaders/vulkan/shared/vertex.glsl reads it as it is");

	GpuVertex PackVertex(const Vertex& v);
	void PackVertices(const Vertex* from, size_t count, GpuVertex* to);
	std::vector<GpuVertex> PackVertices(const std::vector<Vertex>& vertices);

	// The other way, as the shaders do it (tests)
	Vertex UnpackVertex(const GpuVertex& v);

}
