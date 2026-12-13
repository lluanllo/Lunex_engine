#pragma once

/**
 * @file MeshOperations.h
 * @brief What the mesh nodes do to a GeoMesh. Every operation carries the attributes along
 * (gathered, or interpolated where new elements appear). Masks are per element of the domain
 * named (1 = selected).
 */

#include "Geometry/Data/GeometrySet.h"

#include <cstdint>
#include <vector>

namespace Lunex::Geo::MeshOperations {

	using Mask = std::vector<uint8_t>;

	// Removes the selected points (and the faces using them) / faces (and the points only they used)
	GeoMesh DeletePoints(const GeoMesh& mesh, const Mask& points);
	GeoMesh DeleteFaces(const GeoMesh& mesh, const Mask& faces);
	PointCloud DeletePoints(const PointCloud& cloud, const Mask& points);
	Curves DeletePoints(const Curves& curves, const Mask& points);
	Curves DeleteCurves(const Curves& curves, const Mask& curvesMask);
	Instances DeleteInstances(const Instances& instances, const Mask& selected);

	// Selected points closer than `distance` become one (faces that collapse are removed)
	GeoMesh MergeByDistance(const GeoMesh& mesh, float distance, const Mask& points);
	PointCloud MergeByDistance(const PointCloud& cloud, float distance, const Mask& points);

	// Splits the selected faces with more than three corners (quads by the shorter diagonal)
	GeoMesh Triangulate(const GeoMesh& mesh, const Mask& faces);
	void FlipFaces(GeoMesh& mesh, const Mask& faces);
	// Triangles, about `ratio` of them, removed where they matter least (quadric edge collapse;
	// the outline of open meshes is kept). Implemented in MeshDecimate.cpp
	GeoMesh Decimate(const GeoMesh& mesh, float ratio);

	// Every face into quads, `levels` times; smooth moves the points (Catmull-Clark)
	GeoMesh Subdivide(const GeoMesh& mesh, int levels, bool smooth);

	struct ExtrudeResult {
		GeoMesh Mesh;
		Mask Top, Side;   // per face of the result
	};
	// Moves the selected faces by their offset and builds walls around them. Region: connected
	// faces move together (offsets averaged at shared points); individual: each face on its own
	ExtrudeResult ExtrudeFaces(const GeoMesh& mesh, const Mask& faces, const std::vector<glm::vec3>& faceOffsets, bool individual);

	// Scales each group of connected selected faces around `centers` (per face, averaged per group)
	void ScaleFaces(GeoMesh& mesh, const Mask& faces, const std::vector<float>& scales, const std::vector<glm::vec3>& centers);

	// Points of a domain (Point, Face: centers, Corner) with that domain's attributes
	PointCloud ToPoints(const GeoMesh& mesh, Domain domain, const Mask& selected);

	struct DistributeSettings {
		uint32_t Seed = 0;
		float DistanceMin = 0.0f;   // > 0: Poisson disk (no two points closer)
		float DensityMax = 10.0f;   // Poisson disk: candidates per unit of area
	};
	// Random points on the selected faces; `density` per point of the mesh (points per unit of
	// area). The points get "normal", "rotation" (Y along the normal), "id" and the mesh's
	// attributes interpolated
	PointCloud DistributeOnFaces(const GeoMesh& mesh, const Mask& faces, const std::vector<float>& density, const DistributeSettings& settings);

	// Turns `mesh` into the edge-less mesh of a point cloud (Points to Vertices)
	GeoMesh FromPoints(const PointCloud& cloud);

}
