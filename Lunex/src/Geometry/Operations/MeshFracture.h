#pragma once

/**
 * @file MeshFracture.h
 * @brief Breaks a closed mesh into the cells of a Voronoi diagram: every piece keeps its part of the surface, gets
 * faces where it was cut, and knows which pieces it touches and by how much.
 *
 * No engine state and no locks: it can run on any thread. The same settings always give the same pieces.
 */

#include "Resources/Mesh/VertexData.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex::Geo {

	struct FractureSettings {
		enum class Pattern {
			Even = 0,      // pieces of a similar size: concrete, stone
			Clustered,     // small ones in some places and large ones in others: bricks and plaster, ice
			Splinters      // long ones, along its longest side: wood
		};
		int Pieces = 40;
		uint32_t Seed = 1;
		Pattern Shape = Pattern::Even;
		float InsideScale = 1.0f;   // metres that one repetition of the texture of the cut faces covers
	};

	struct FracturePart {   // one submesh
		std::vector<Vertex> Vertices;
		std::vector<uint32_t> Indices;
	};

	struct FracturePiece {
		std::vector<FracturePart> Parts;   // one per part given, and the cut faces last
		std::vector<glm::vec3> Points;     // its corners, each once: what its collision shape is made from
		glm::vec3 Center{ 0.0f };          // of its volume
		float Volume = 0.0f;
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };
	};

	struct FractureLink {      // two pieces that share a face
		int A = 0, B = 0;
		float Area = 0.0f;
		glm::vec3 Center{ 0.0f };
	};

	struct FractureResult {
		std::vector<FracturePiece> Pieces;
		std::vector<FractureLink> Links;
		bool Closed = true;    // false: the mesh has holes, and some cuts may be missing
	};

	// `parts` in the space the pieces are wanted in (metres: scaled as the entity is). `mostPieces`: a cell that
	// cuts the mesh in two separate places gives two pieces, up to this many in all
	FractureResult Fracture(const std::vector<FracturePart>& parts, const FractureSettings& settings, int mostPieces = 500);

}
