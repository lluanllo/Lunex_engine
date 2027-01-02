#pragma once

/**
 * @file Builder.h
 * @brief A recipe turned into a mesh, one surface per part. Plain CPU work, any thread; the same recipe and seed always
 * give the same thing.
 *
 * What the vertices carry besides their position, normal and image coordinates (NatureLooks and the wind read it):
 *   TexCoords    leaves: 0..1 across and along; stems: turns around, and meters along; rocks: meters from two sides
 *   TexCoords1   x: a number of its own for each piece, 0..1. y: 0 at its base, 1 at its tip (stems: their radius)
 *   Color        plants: how far a wind of 12 m/s takes it (meters), the moment of its leaf, how much it
 *                trembles (meters; stems do not, and have there how far along they are, 0 to -1), and the light that
 *                gets there (0..1).
 *                rocks and crystals: hollow (0) to edge (1), meters across its layers (crystals: height 0..1), how near
 *                a vein is (1 inside), the light
 */

#include "Recipe.h"
#include "Renderer/Lod/MeshLods.h"
#include "Resources/Mesh/VertexData.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Lunex::Nature {

	enum class Skin : uint8_t { Outside, Inside, Bare, Slots };   // Inside: where it was cut or broken. Bare: wood without its bark

	// A model has as many as materials: Outside, and from Slots on
	inline Skin SkinOf(int slot) { return slot == 0 ? Skin::Outside : static_cast<Skin>(static_cast<int>(Skin::Slots) + slot - 1); }
	inline int SlotOf(Skin skin) { return skin < Skin::Slots ? 0 : static_cast<int>(skin) - static_cast<int>(Skin::Slots) + 1; }

	struct Surface {
		uint32_t Part = 0;                     // Id
		Skin Of = Skin::Outside;
		std::vector<Vertex> Vertices;
		std::vector<uint32_t> Indices;
		// From far (Parts/Far.cpp): its own vertices come after the first `Near`. Empty: any simplification does
		MeshLods Far;
		size_t Near = 0;
		bool Thin = false;                     // strands: no voxel is as narrow as they are
	};

	// Where things of the panel can be grabbed, and what the collision of a trunk is made from
	struct Segment { glm::vec3 From{ 0.0f }, To{ 0.0f }; float RadiusFrom = 0.0f, RadiusTo = 0.0f; uint32_t Part = 0; };

	// The largest piece of each part, for the handles of the panel
	struct Grip { uint32_t Part = 0; glm::vec3 Base{ 0.0f }, Along{ 0, 1, 0 }, Side{ 1, 0, 0 }; float Length = 0.0f, Width = 0.0f; };

	// Where a colony of lichen grew
	struct LichenColony { uint32_t Part = 0; glm::vec3 At{ 0.0f }; float Radius = 0.0f; };

	struct Shape {
		std::vector<Surface> Surfaces;
		std::vector<Grip> Grips;
		std::vector<Segment> Trunks;           // of the stems on the ground
		std::vector<LichenColony> Colonies;
		std::vector<glm::vec3> Walls;          // three by three: of the hollow ones, coarse, for the collision
		std::vector<std::pair<uint32_t, uint32_t>> Pieces;   // Id of a part, and how many it has
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };
		size_t Triangles = 0;
		std::string Warning;                   // it was cut short
		bool Stopped = false;                  // `stop` said so: not to be used
	};

	inline constexpr size_t kMaxTriangles = 6'000'000;

	// `stop`: asked now and then; true leaves it half done
	Shape Build(const Recipe& recipe, const std::function<bool()>& stop = {});

}
