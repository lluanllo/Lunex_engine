#pragma once

/**
 * @file ShapeKeys.h
 * @brief Blender's shape keys: shapes of a mesh mixed by value. Each key moves the vertices by
 * (its shape - the shape it is relative to, the basis by default) x value, masked by a vertex
 * group; the value stays in the key's slider range, can be animated (key_blocks["Name"].value
 * curves in an action) or computed by a driver (corrective shapes from bone rotations).
 *
 * Imported keys take their shape from the model (glTF morph targets, FBX blend shapes); keys
 * made in the editor (New Shape from Mix, mirrored copies) keep it here.
 */

#include "Animation/Curves/Driver.h"
#include "Resources/Mesh/Mesh.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <functional>
#include <string>
#include <vector>

namespace Lunex::Anim {

	// A shape of one submesh: sparse offsets from the basis
	struct ShapeGeometry {
		std::vector<uint32_t> Vertices;
		std::vector<glm::vec3> Position;
		std::vector<glm::vec3> Normal;
		bool Empty() const { return Vertices.empty(); }
	};

	struct ShapeKey {
		std::string Name;
		float Value = 0.0f;
		float SliderMin = 0.0f, SliderMax = 1.0f;   // Blender allows -10..10
		bool Mute = false;
		std::string VertexGroup;                     // empty: every vertex fully
		std::string RelativeTo;                      // empty: the basis
		bool Imported = true;                        // shape from the model's morph target of this name
		std::vector<ShapeGeometry> Geometry;         // not imported: per submesh
		bool UseDriver = false;
		DrivenProperty Driver;                       // DataPath key_blocks["Name"].value

		// This frame's value when an action or a driver sets it (not saved, no undo step); NaN: Value
		float Current = std::numeric_limits<float>::quiet_NaN();

		float Shown() const { return std::isnan(Current) ? Value : Current; }
		float Effective() const { return Mute ? 0.0f : std::clamp(Shown(), SliderMin, SliderMax); }
	};

	// The value a data path points at: key_blocks["Name"].value -> Name
	bool ParseShapeKeyPath(const std::string& path, std::string& name);
	std::string ShapeKeyPath(const std::string& name);

	// Where a key's shape is for a submesh (imported: the mesh's morph target of that name)
	const ShapeGeometry* KeyGeometry(const ShapeKey& key, size_t mesh, const Mesh& target, ShapeGeometry& scratch);

	// The mixed vertices of a submesh. groupWeight(group, vertex) masks keys with a vertex group
	void MixShapes(const std::vector<Vertex>& basis, size_t meshIndex, const Mesh& mesh, const std::vector<ShapeKey>& keys,
		const std::function<float(const std::string&, uint32_t)>& groupWeight, std::vector<Vertex>& out);

	// The current mix as a shape (New Shape from Mix): what the vertices are minus the basis
	ShapeGeometry ShapeFromMix(const std::vector<Vertex>& basis, const std::vector<Vertex>& mixed);

	// The shape mirrored across X: each vertex takes its mirror's offset, X flipped
	ShapeGeometry MirrorShape(const ShapeGeometry& shape, const std::vector<int>& mirror, size_t vertexCount);

	// Compact text of a shape (positions and normals as float bits, varint indices, base64)
	std::string EncodeShape(const ShapeGeometry& shape);
	bool DecodeShape(const std::string& text, ShapeGeometry& shape);
}
