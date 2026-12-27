#pragma once

/**
 * @file CableRope.h
 * @brief The rope of a CableComponent: how it hangs, how it moves and the tube that is drawn.
 *
 * A row of points at the same distance (position based, small substeps). An end is held where it is told or is
 * loose. The length holds without many passes: besides its neighbours, no point may be farther from a held end
 * than the rope between them.
 *
 * No scene and no physics world here: whoever steps it gives the forces and what it hits.
 */

#include "Resources/Mesh/Mesh.h"

#include <glm/glm.hpp>

#include <functional>
#include <vector>

namespace Lunex {

	class CableRope {
	public:
		struct Settings {
			float Stiffness = 0.0f;          // 0: a string; 1: a bar that hardly bends
			float Damping = 0.4f;            // 1/s
			int Substeps = 6;
		};
		// The acceleration of a point of the rope, by where it is and how it moves
		using Forces = std::function<glm::vec3(const glm::vec3& position, const glm::vec3& velocity)>;
		// Puts a point that went from `from` to `to` out of what it hit. False: it hit nothing
		using Hits = std::function<bool(const glm::vec3& from, glm::vec3& to)>;

		// `count` + 1 points of a rope of `length` that hangs between two places (a catenary; straight when it does not reach).
		// `up`: against gravity
		static std::vector<glm::vec3> Hang(const glm::vec3& from, const glm::vec3& to, float length, int count, const glm::vec3& up = { 0.0f, 1.0f, 0.0f });

		void Make(const std::vector<glm::vec3>& points, float length);
		bool Empty() const { return m_Points.empty(); }

		// Where its ends are held from now on; null: loose
		void Hold(const glm::vec3* from, const glm::vec3* to);
		// A hand on one of its points (-1: none), that goes as far as the rope lets it
		void Grab(int point) { m_Grabbed = point; if (point >= 0) m_Hand = m_Points[static_cast<size_t>(point)].Position; }
		void MoveHand(const glm::vec3& to) { m_Hand = to; }
		int Grabbed() const { return m_Grabbed; }
		glm::vec3 At(int point) const { return m_Points[static_cast<size_t>(point)].Position; }
		void Step(float dt, const Settings& settings, const Forces& forces, const Hits& hits);

		// Parts it at a fraction of its length: this one keeps the part of its beginning, with its end loose; returns the other
		CableRope CutAt(float fraction);
		// Speed (m/s) for the points within `radius` of a place
		void Push(const glm::vec3& at, const glm::vec3& speed, float radius);
		// The same away from there
		void Blast(const glm::vec3& from, float speed, float radius);

		std::vector<glm::vec3> Points() const;
		float Length() const { return m_Rest * static_cast<float>(m_Points.empty() ? 0 : m_Points.size() - 1); }
		void SetLength(float metres) { if (m_Points.size() > 1) m_Rest = metres / static_cast<float>(m_Points.size() - 1); }
		float Fastest() const;               // m/s, of its points
		// How far its length does not reach between the held ends (m, 0 while it hangs)
		float Overstretch() const;

	private:
		struct Point { glm::vec3 Position{ 0.0f }, Previous{ 0.0f }, Velocity{ 0.0f }; };
		std::vector<Point> m_Points;
		float m_Rest = 0.0f;                 // between two points
		bool m_HeldFrom = false, m_HeldTo = false;
		glm::vec3 m_From{ 0.0f }, m_To{ 0.0f }, m_Hand{ 0.0f };
		int m_Grabbed = -1;
	};

	// The tube round a row of points, closed at its ends. The same counts give the same triangles, so a mesh that is
	// already made only needs its vertices. U goes round it, V along it (once every `tile` metres)
	namespace CableTube {
		std::vector<Vertex> Vertices(const std::vector<glm::vec3>& points, float radius, int sides, float tile);
		std::vector<uint32_t> Indices(size_t points, int sides);
	}

}
