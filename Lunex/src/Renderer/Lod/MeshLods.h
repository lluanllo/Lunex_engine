#pragma once

/**
 * @file MeshLods.h
 * @brief Levels of detail of a mesh for the camera and the shadow maps: simplified triangle lists
 * over the mesh's own vertices (so skinning and every attribute keep working), and which of them a
 * view may draw. Pure CPU.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	// What the levels are built from: a copy of its own, so the mesh may go while a job works
	struct LodSource {
		std::vector<glm::vec3> Positions, Normals;
		std::vector<glm::vec2> UVs;
		// Skinned meshes only (the second four influences may be missing)
		std::vector<glm::ivec4> BoneIDs, BoneIDs2;
		std::vector<glm::vec4> BoneWeights, BoneWeights2;
		std::vector<uint32_t> Indices;
	};

	inline constexpr int kMaxMeshLods = 4;
	inline constexpr size_t kMinLodTriangles = 200;   // smaller meshes: not worth it

	struct MeshLods {
		// Error: how far the surface moved (mesh units), never less than the level before
		struct Level { uint32_t First = 0, Count = 0; float Error = 0.0f; };
		std::vector<uint32_t> Indices;   // every level's, one after another
		std::vector<Level> Levels;       // the simplified ones only, finer first
	};

	MeshLods BuildMeshLods(const LodSource& source);

	// The coarsest level whose error covers at most `maxPixels` on screen; -1 = the full mesh.
	// `scale`: of the model. `distance`: to the nearest point of the object (<= 0: the eye is inside).
	// `pixelsPerUnit`: pixels one unit covers at distance 1
	int ChooseLod(const MeshLods::Level* levels, int count, float scale, float distance, float pixelsPerUnit, float maxPixels);

}
