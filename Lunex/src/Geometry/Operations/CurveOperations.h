#pragma once

/**
 * @file CurveOperations.h
 * @brief Curve primitives (on the ground plane XZ unless they rise: Y up) and what the curve
 * nodes do with curves: resample, trim, reverse, sweep a profile (Curve to Mesh), points along
 * them, fill them.
 *
 * Frames along a curve: tangent T, normal N (minimum twist, tilt applied). A profile, drawn on
 * the XZ plane like every flat primitive, is swept with X -> N, Y -> T, Z -> N x T; points get
 * the same frame as their rotation.
 */

#include "Geometry/Data/GeometrySet.h"

namespace Lunex::Geo::CurveOperations {

	// ----- Primitives (one curve each) -----
	Curves Line(const glm::vec3& start, const glm::vec3& end);
	Curves Circle(int resolution, float radius);
	Curves Rectangle(float width, float height);
	Curves Star(int points, float innerRadius, float outerRadius, float twist);
	Curves Spiral(int resolution, float rotations, float startRadius, float endRadius, float height, bool reverse);
	Curves QuadraticBezier(int resolution, const glm::vec3& start, const glm::vec3& middle, const glm::vec3& end);

	// ----- Operations -----
	// `counts` per curve: the new number of evenly spaced points (<= 0 keeps the curve)
	Curves Resample(const Curves& curves, const std::vector<int>& counts);
	// Keeps the part of each curve between `start` and `end` (lengths along it)
	Curves Trim(const Curves& curves, const std::vector<float>& start, const std::vector<float>& end);
	void Reverse(Curves& curves, const std::vector<int>& selected);

	// Sweeps `profile` along every curve (scaled by the "radius" point attribute). No profile:
	// the curve points as loose points. `fillCaps` closes cyclic profiles at open ends
	GeoMesh ToMesh(const Curves& curves, const Curves* profile, bool fillCaps);
	// The curve points with "tangent", "normal" and "rotation" (Euler) point attributes
	PointCloud ToPoints(const Curves& curves);
	// One face per curve (or triangles), turned to face +Y
	GeoMesh Fill(const Curves& curves, bool triangles);

	// Rotation (XYZ Euler) of the frame of each point
	std::vector<glm::vec3> Rotations(const Curves& curves);

}
