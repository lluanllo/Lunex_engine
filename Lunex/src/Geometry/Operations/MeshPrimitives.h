#pragma once

/**
 * @file MeshPrimitives.h
 * @brief The basic meshes of the geometry nodes, centered on the origin with the engine's axes
 * (Y up). Every one carries the "uv_map" corner attribute; curved ones are shaded smooth.
 *
 * GeoMesh stores no edges, so the edge-only primitives of Blender (Mesh Line, an unfilled
 * circle) are loose points here.
 */

#include "Geometry/Data/GeoMesh.h"

namespace Lunex::Geo::MeshPrimitives {

	enum class Fill { None, NGon, TriangleFan };

	// On the XZ plane facing +Y
	GeoMesh Grid(float sizeX, float sizeZ, int verticesX, int verticesZ);
	GeoMesh Cube(const glm::vec3& size, int verticesX, int verticesY, int verticesZ);
	GeoMesh UVSphere(float radius, int segments, int rings);
	GeoMesh IcoSphere(float radius, int subdivisions);
	// Along Y: a cylinder when both radii are equal, a cone when one is zero
	GeoMesh Cone(int vertices, int sideSegments, float radiusTop, float radiusBottom, float depth, Fill fill);
	// On the XZ plane
	GeoMesh Circle(int vertices, float radius, Fill fill);
	GeoMesh Line(int count, const glm::vec3& start, const glm::vec3& offset);

}
