#pragma once

/**
 * @file ModelConversion.h
 * @brief Geometry to the engine's models and back. The renderers (OpenGL, Vulkan, path tracer)
 * and the physics read Models, so geometry nodes hand them one: a submesh per material slot,
 * normals from the "smooth" face attribute (smooth faces average their normals, flat ones keep
 * the face normal: sharp edges between them) and the ones an imported model came with ("normal_group",
 * "normal_offset": see GeoMesh.h), UVs from "uv_map", tangents from the UVs.
 *
 * Turning geometry into a model has two steps: the vertices and triangles (BuildModelData, plain
 * CPU work, any thread) and the GPU buffers (CreateModel, the thread that owns the graphics API).
 */

#include "Core/Core.h"
#include "Geometry/Data/GeometrySet.h"
#include "Resources/Mesh/Mesh.h"

#include <string>
#include <vector>

namespace Lunex {
	class Model;
	namespace Anim { struct SkinWeights; }
}

namespace Lunex::Geo::ModelConversion {

	struct ModelResult {
		Ref<Lunex::Model> Model;                // null when the geometry has no faces
		std::vector<std::string> Materials;     // material asset of each submesh ("" = the entity's)
		size_t Triangles = 0;
	};

	// Vertices and triangles of the model, one mesh per material slot that has faces
	struct ModelData {
		struct MeshData {
			std::vector<Vertex> Vertices;
			std::vector<uint32_t> Indices;
			uint32_t Slot = 0;                  // index in Materials
		};
		std::vector<MeshData> Meshes;
		std::vector<std::string> Materials;     // material asset of each slot ("" = the entity's)
		size_t Triangles = 0;
	};

	// The faces of the geometry (instances realized); points and curves are not drawn. Any thread
	ModelData BuildModelData(const GeometrySet& geometry);
	// The model with its GPU buffers: on the graphics thread
	ModelResult CreateModel(ModelData&& data);
	// Both steps at once
	ModelResult ToModel(const GeometrySet& geometry);

	// The triangles of a model as a mesh: points welded by position, "uv_map", "smooth" where the
	// vertex normals were not the face's, one material slot per submesh (`materials`, may be empty)
	// `groups`: the entity's vertex groups; each becomes a float point attribute with its name
	GeoMesh FromModel(const Model& model, const std::vector<std::string>& materials = {}, const Anim::SkinWeights* groups = nullptr);
	// The same from triangles that are not a model yet
	struct Triangles { const Vertex* Vertices = nullptr; size_t VertexCount = 0; const std::vector<uint32_t>* Indices = nullptr; uint32_t Slot = 0; };
	GeoMesh FromTriangles(const std::vector<Triangles>& parts, const std::vector<std::string>& materials);

}
