#pragma once

/**
 * @file SpillShape.h
 * @brief A thread of water along a curve: how it lies on the ground, falls where there is none, gets faster and thinner on
 * the way down, and how much of it there is while its tap opens and closes. Only glm: the tests build it alone.
 */

#include "Physics/Water/WaterShape.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <vector>

namespace Lunex {

	class SpillShape {
	public:
		// A line across it. Heights are metres over its Center, straight up
		struct Row {
			glm::vec3 Center{ 0.0f }, Right{ 1.0f, 0.0f, 0.0f }, Up{ 0.0f, 1.0f, 0.0f }, Forward{ 0.0f, 0.0f, -1.0f };
			float Free = 0.0f;         // 0: it lies on the ground, 1: it falls through the air
			float Fallen = 0.0f;       // seconds that it has been in the air
			float Along = 0.0f;        // metres from the start
			float Speed = 1.0f;        // m/s
			float Time = 0.0f;         // seconds that the water takes to come here
			float Half = 0.1f;         // metres to each side
			float Thick = 0.05f;       // metres in the middle
		};

		// How far over the curve the ground is looked for, and under it: a curve is drawn more or less on the ground
		static float Reach(float thickness) { return std::max(0.3f, thickness * 3.0f); }
		// The sheet whose depths (up to twice Reach) say where the ground is: along the line, Reach over it
		static WaterShape Sheet(const std::vector<glm::vec3>& line, float width, float thickness);
		static SpillShape Make(const WaterShape& sheet, const std::vector<float>& depths, float width, float thickness, float speed);

		bool Empty() const { return m_Rows.size() < 2; }
		int Columns() const { return m_Columns; }
		const std::vector<Row>& Rows() const { return m_Rows; }
		float Length() const { return m_Rows.empty() ? 0.0f : m_Rows.back().Along; }
		float Seconds() const { return m_Rows.empty() ? 0.0f : m_Rows.back().Time; }
		// Of the ground under a row, metres over its Center; side: -1 left, 1 right. Under what falls: the middle of it
		float GroundAt(int row, float side) const;
		// Height of the bottom and of the top of the water there, over the Center
		glm::vec2 Between(int row, float side) const;

	private:
		std::vector<Row> m_Rows;
		std::vector<float> m_Ground;   // m_Columns for each row
		int m_Columns = 0;
		float m_Half = 0.1f;           // metres to each side that m_Ground covers
	};

	// A tap that was opened and closed: whether the water that left it some seconds ago was flowing
	class WaterTap {
	public:
		void Reset(bool open) { m_First = open; m_Turns.clear(); }
		void Set(bool open, double now, double forget);   // forget: older turns than that many seconds do not matter
		bool IsOpen() const { return m_First != (m_Turns.size() % 2 == 1); }
		// 0 none, 1 all of it. ease: seconds that its front and its end take to grow
		float At(double when, float ease) const;

	private:
		bool m_First = true;           // before the first turn
		std::vector<double> m_Turns;
	};

}
