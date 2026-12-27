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
	class LooseGrains;

	struct LooseTileMesh {
		std::vector<Vertex> Vertices;
		std::vector<uint32_t> Indices;       // none: there is nothing to see in it
	};

	// `toModel`: from the space of the field to the one of its entity. Safe on any thread while nobody changes the field.
	// The colour of a vertex: how packed it is, its thickness (metres, up to 1), how far it is under what is round it; and
	// its alpha, how stirred up it is
	struct LooseLook {
		const LooseGrains* Grains = nullptr;     // the lumps that lie on it are part of its mesh
		float Lumps = 0.0f;                      // metres that its surface goes up and down where it is stirred up
		bool Stones = false;                     // its lumps have faces, not round
	};
	LooseTileMesh BuildLooseTile(const LooseField& field, int tile, const glm::mat4& toModel, const LooseLook& look = {});
	// Those that fly: room for `room` of them (those that are missing are points), so that it is the same mesh while they move
	LooseTileMesh BuildLooseFlying(const LooseGrains& grains, int room, const glm::mat4& toModel, bool stones);

}
