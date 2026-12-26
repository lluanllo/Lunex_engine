#pragma once

/**
 * @file WaterShape.h
 * @brief Where a body of water is: a sheet of cells laid over a rectangle (a lake) or along a curve (a river), and how
 * deep the ground leaves each cell. Only glm: the tests build it alone.
 *
 * A place in it is (across, along) in metres, from the left bank and from the start.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace Lunex {

	class WaterShape {
	public:
		static constexpr int kMaxCells = 40000;

		// A line across the water: the vertices of the sheet are on them
		struct Row {
			glm::vec3 Center{ 0.0f }, Right{ 1.0f, 0.0f, 0.0f }, Up{ 0.0f, 1.0f, 0.0f }, Forward{ 0.0f, 0.0f, -1.0f };
		};

		// `place` has no scale. Cells are larger than asked for when there would be more than kMaxCells
		static WaterShape Lake(const glm::mat4& place, const glm::vec2& size, float cell);
		// `line`: points along it, as close together as its bends need
		static WaterShape River(const std::vector<glm::vec3>& line, float width, float cell);

		bool Empty() const { return m_Rows.size() < 2; }
		bool IsRiver() const { return m_River; }
		int Across() const { return m_Across; }
		int Along() const { return m_Along; }
		int CellCount() const { return m_Across * m_Along; }
		glm::vec2 Cell() const { return m_Cell; }                     // metres
		glm::vec2 Size() const { return m_Cell * glm::vec2(m_Across, m_Along); }
		const std::vector<Row>& Rows() const { return m_Rows; }       // Along() + 1

		Row RowAt(float along) const;
		glm::vec3 PointAt(const glm::vec2& at) const;                 // of the still surface
		glm::vec3 CellCenter(int x, int y) const { return PointAt((glm::vec2(x, y) + 0.5f) * m_Cell); }
		// The place of the water nearest to a point. False: it is not over it nor under it
		bool Find(const glm::vec3& point, glm::vec2& at) const;
		void Bounds(glm::vec3& min, glm::vec3& max) const;

		bool Folds() const { return m_Folds; }                        // it is too wide for one of its bends
		float Rises() const { return m_Rises; }                       // metres that it climbs, all its climbs together
		// How much it falls for each metre along: 0 level, 1 at 45 degrees
		float Slope(int row) const;

		// How deep the water is over each cell, at most `depth`; 0 where the ground (or a rock) comes out of it
		std::vector<float> Depths(const std::vector<glm::vec3>& corners, float depth) const;   // three corners for each triangle

		// Those depths without the water that reaches an edge: what is left is held by the ground
		std::vector<float> OnlyBasins(std::vector<float> depths, float dry) const;

	private:
		void MakeBins();

		std::vector<Row> m_Rows;
		int m_Across = 0, m_Along = 0;
		glm::vec2 m_Cell{ 1.0f };
		bool m_River = false, m_Folds = false;
		float m_Rises = 0.0f;
		// Rows by where they are, seen from above
		glm::vec2 m_BinFrom{ 0.0f };
		float m_BinSize = 1.0f;
		glm::ivec2 m_Bins{ 0 };
		std::vector<uint32_t> m_BinStart, m_BinRows;
	};

}
