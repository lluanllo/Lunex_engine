#pragma once

/**
 * @file SoftLattice.h
 * @brief The simple solid that moves in place of a mesh: the cells of a grid that its inside fills, cut into tetrahedra.
 * What is drawn and what touches the world are points inside those cells. At rest, no physics world and no engine state.
 */

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace Lunex {

	// A point that goes with a cell: weights of its eight corners, from its place in it (0..1 on each axis)
	struct SoftBinding {
		uint32_t Cell = 0;
		glm::vec3 At{ 0.0f };
	};

	struct SoftTetra {
		std::array<uint32_t, 4> P{};
		glm::mat3 InverseRest{ 1.0f };
		float Volume = 0.0f;          // cubic metres, times how full its cell is
	};

	class SoftLattice {
	public:
		static constexpr int kMostCells = 4096;

		// A triangle mesh in metres. `resolution`: cells along its longest side
		SoftLattice(const std::vector<glm::vec3>& positions, const std::vector<uint32_t>& indices, int resolution);

		bool Empty() const { return Cells.empty(); }
		SoftBinding Bind(const glm::vec3& point) const;   // to the nearest cell that is there
		// Signed distance to the surface at rest, negative inside; its gradient
		float Distance(const glm::vec3& point, glm::vec3* gradient = nullptr) const;
		// The surface at rest, exactly, seen from a point near it: a point of it and the way out of it there
		void Surface(const glm::vec3& point, glm::vec3& at, glm::vec3& normal) const;

		// Corner c of a cell: x = c & 1, y = c >> 1 & 1, z = c >> 2
		static std::array<float, 8> Weights(const glm::vec3& at);
		template<typename Get> static glm::vec3 Blend(const std::array<uint32_t, 8>& cell, const glm::vec3& at, Get&& position) {
			const std::array<float, 8> w = Weights(at);
			glm::vec3 p(0.0f);
			for (int c = 0; c < 8; c++) p += position(cell[c]) * w[c];
			return p;
		}

		std::vector<glm::vec3> Points;                    // the corners of its cells
		std::vector<float> Share;                         // of the mass, of each: they add up to 1
		// In eight groups (First): the cells of a group share no corner, so they can move at the same time
		std::vector<std::array<uint32_t, 8>> Cells;
		std::array<uint32_t, 9> First{};
		std::vector<SoftTetra> Tetras;                    // five in each cell, in order
		std::vector<glm::uvec2> Edges;                    // of those tetrahedra, each one once
		std::vector<SoftBinding> Skin;                    // points all over the surface: what touches
		float SkinSpacing = 0.1f;
		glm::vec3 CellSize{ 0.0f }, Center{ 0.0f };       // Center: of mass
		float Volume = 0.0f;
		bool Closed = true;                               // false: the mesh has holes, only its walls are filled

	private:
		void MakeField(const std::vector<glm::vec3>& positions, const std::vector<uint32_t>& indices);
		void ScatterSkin(const std::vector<glm::vec3>& positions, const std::vector<uint32_t>& indices);

		glm::vec3 m_Origin{ 0.0f };
		glm::ivec3 m_Counts{ 0 };
		std::vector<int> m_CellAt;                        // -1: empty
		// Distances at the nodes of a grid three times as fine
		glm::vec3 m_FieldOrigin{ 0.0f }, m_FieldStep{ 1.0f };
		glm::ivec3 m_FieldNodes{ 0 };
		std::vector<float> m_Field;
		std::vector<int> m_Nearest;                       // the triangle nearest to each node
		std::vector<glm::vec3> m_Corners;                 // three for each triangle
	};

	// Closest point of a triangle
	glm::vec3 ClosestOnTriangle(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c);

}
