#pragma once

/**
 * @file LooseMesh.h
 * @brief What is seen of a LooseField: a mesh for each of its tiles, coarser where it is flat.
 */

#include "Resources/Mesh/VertexData.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	class LooseField;

	struct LooseTileMesh {
		std::vector<Vertex> Vertices;
		std::vector<uint32_t> Indices;       // none: there is nothing to see in it
	};

	// `toModel`: from the space of the field to the one of its entity. Safe on any thread while nobody changes the field.
	// The colour of a vertex: how packed it is, its thickness (metres, up to 1), how far it is under what is round it
	LooseTileMesh BuildLooseTile(const LooseField& field, int tile, const glm::mat4& toModel);

}
