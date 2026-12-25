#pragma once

/**
 * @file VertexData.h
 * @brief The CPU side of a mesh: what the importer, the model cache and Mesh share (no GPU types)
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {

	/**
	 * @struct Vertex
	 * @brief Standard vertex format
	 */
	struct Vertex {
		glm::vec3 Position;
		glm::vec3 Normal;
		glm::vec2 TexCoords;
		glm::vec3 Tangent;
		glm::vec3 Bitangent;
		int EntityID = -1;
		// Second UV set and vertex color (glTF TEXCOORD_1 / COLOR_0). After EntityID: the offsets
		// above are what older shaders and the depth-only passes read
		glm::vec2 TexCoords1{ 0.0f };
		glm::vec4 Color{ 1.0f };
	};

	/**
	 * @struct MorphTarget
	 * @brief A shape the mesh was imported with (glTF morph target, FBX blend shape): sparse
	 * offsets from the basis vertices. Shape keys (ShapeKeysComponent) mix them.
	 */
	struct MorphTarget {
		std::string Name;
		float DefaultWeight = 0.0f;
		std::vector<uint32_t> Vertices;            // the vertices it moves
		std::vector<glm::vec3> PositionDeltas;     // per entry of Vertices
		std::vector<glm::vec3> NormalDeltas;
	};

}
