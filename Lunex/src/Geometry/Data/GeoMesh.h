#pragma once

/**
 * @file GeoMesh.h
 * @brief Polygon mesh of the geometry nodes: points, faces of any size (corners), attributes on
 * the point, face and corner domains, material slots.
 *
 * Built-in attributes outside the sets: positions. By convention:
 *   face   "material_index" (Int)   slot in Materials
 *   face   "smooth" (Bool)          shaded smooth (normals averaged at the points)
 *   corner "uv_map" (Vector)        texture coordinates (z unused)
 * and, in the smooth faces of an imported model, so that its normals are kept (as Blender does, they are
 * relative to the surface: they follow it when it is deformed):
 *   corner "normal_group" (Float)   only corners of one point with the same number average their normals
 *                                   (0 where there is one group; else 1 to 2, a different one per group)
 *   corner "normal_offset" (Vector) what its normal differs from that average, in the axes of the corner
 *                                   (x: along the edge to the next one, z: the average normal)
 */

#include "Attribute.h"

#include <initializer_list>
#include <string>
#include <vector>

namespace Lunex::Geo {

	struct GeoMesh {
		std::vector<glm::vec3> Positions;
		std::vector<int> FaceOffsets{ 0 };   // face f uses corners [FaceOffsets[f], FaceOffsets[f + 1])
		std::vector<int> CornerPoints;        // point of every corner
		AttributeSet PointAttributes, FaceAttributes, CornerAttributes;
		std::vector<std::string> Materials;   // material asset path per slot ("" = default material)

		size_t PointCount() const { return Positions.size(); }
		size_t FaceCount() const { return FaceOffsets.size() - 1; }
		size_t CornerCount() const { return CornerPoints.size(); }
		int FaceStart(size_t face) const { return FaceOffsets[face]; }
		int FaceSize(size_t face) const { return FaceOffsets[face + 1] - FaceOffsets[face]; }
		size_t DomainSize(Domain domain) const;
		AttributeSet* Attributes(Domain domain);
		const AttributeSet* Attributes(Domain domain) const;

		int AddPoint(const glm::vec3& p) { Positions.push_back(p); return static_cast<int>(Positions.size()) - 1; }
		void AddFace(std::initializer_list<int> points) { AddFace(points.begin(), points.size()); }
		void AddFace(const int* points, size_t count);
		// Sets every attribute array to its domain size (after adding points / faces directly)
		void SyncAttributeSizes();

		// Derived data
		std::vector<glm::vec3> FaceNormals() const;
		std::vector<glm::vec3> PointNormals() const;   // area weighted average of the faces around
		std::vector<glm::vec3> FaceCenters() const;
		std::vector<float> FaceAreas() const;

		// Values of one domain seen from another: gathered or averaged (Blender's domain interpolation)
		Array Adapt(const Array& values, Domain from, Domain to) const;
		// Appends another mesh (materials matched by path, attributes merged)
		void Append(const GeoMesh& other);
	};

}
