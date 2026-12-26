#pragma once

/**
 * @file Spline.h
 * @brief A curve through points (linear, Catmull-Rom or Bezier), open or closed, measured by distance
 * so that whatever walks it goes at a steady speed. Only glm: the tests build it alone.
 */

#include <glm/glm.hpp>

#include <vector>

namespace Lunex::Math {

	struct SplinePoint {
		glm::vec3 Position{ 0.0f };
		// Bezier handles, from the point. The other kinds ignore them
		glm::vec3 TangentIn{ 0.0f }, TangentOut{ 0.0f };
		bool operator==(const SplinePoint& o) const { return Position == o.Position && TangentIn == o.TangentIn && TangentOut == o.TangentOut; }
	};

	enum class SplineKind { CatmullRom = 0, Bezier, Linear };

	class Spline {
	public:
		Spline() = default;
		Spline(const std::vector<SplinePoint>& points, SplineKind kind, bool closed) { Build(points, kind, closed); }

		// Not finite numbers are taken as 0. With less than two points it is a point, or nothing
		void Build(const std::vector<SplinePoint>& points, SplineKind kind, bool closed);

		float Length() const { return m_Length; }
		bool Empty() const { return m_Samples.empty(); }
		bool Closed() const { return m_Closed; }
		// Distances outside 0..Length are clamped
		glm::vec3 PositionAt(float distance) const;
		glm::vec3 TangentAt(float distance) const;      // unit length
		// The distance along the curve of its point closest to `point`
		float Closest(const glm::vec3& point) const;

	private:
		struct Sample { glm::vec3 Position; float Distance; };
		std::vector<Sample> m_Samples;
		float m_Length = 0.0f;
		bool m_Closed = false;
	};

}
