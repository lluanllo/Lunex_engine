#pragma once

/**
 * @file VertexGroups.h
 * @brief Blender's vertex groups of any mesh (SkinWeights holds them; bones are one user of them):
 * reading a group as one value per vertex, the tools of the list and the ways of making a group
 * without painting.
 */

#include "SkinWeights.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {
	class Model;
}

namespace Lunex::Anim {

	using GroupLayer = std::vector<std::vector<float>>;   // one value per [submesh][vertex]

	// The geometry of one submesh, as the makers and the sampling need it
	struct GroupMesh {
		std::vector<glm::vec3> Positions, Normals;
		std::vector<glm::vec4> Colors;
		const std::vector<uint32_t>* Indices = nullptr;   // of the model: it must outlive this
		uint32_t MaterialSlot = 0;
	};
	std::vector<GroupMesh> GroupMeshes(const Model& model);
	std::vector<size_t> VertexCounts(const Model& model);
	std::vector<size_t> VertexCounts(const std::vector<GroupMesh>& meshes);

	// Whether the weights were made for a mesh with these vertices (when not, they are kept but not used)
	bool Fits(const SkinWeights& weights, const std::vector<size_t>& vertices);
	bool Fits(const SkinWeights& weights, const Model& model);
	// New weights (no list of vertices yet): one empty list per vertex
	void Shape(SkinWeights& weights, const std::vector<size_t>& vertices);

	// The values of a group over one submesh: all 1 when the name is empty; all 0 when the group does
	// not exist or the weights are of another mesh
	std::vector<float> GroupValues(const SkinWeights& weights, size_t mesh, const std::string& group, bool invert, size_t vertices);
	GroupLayer GroupValues(const SkinWeights& weights, const std::vector<size_t>& vertices, const std::string& group, bool invert);
	GroupLayer ReadGroup(const SkinWeights& weights, int group);
	void WriteGroup(SkinWeights& weights, int group, const GroupLayer& values);

	// "base", or "base.001"... when there is one already
	std::string FreeGroupName(const SkinWeights& weights, const std::string& base);
	int CopyGroup(SkinWeights& weights, int group);
	// order[new index] = old index; the groups left out are removed. The locks follow theirs
	void ReorderGroups(SkinWeights& weights, std::vector<uint8_t>& locked, const std::vector<int>& order);
	// Into new weights (made from the bones) the groups of `before` they do not have
	void KeepOtherGroups(SkinWeights& made, const SkinWeights& before);

	// Each value towards the mean of its neighbours (vertices at the same place are one)
	void SmoothLayer(GroupLayer& values, const std::vector<GroupMesh>& meshes, int iterations);
	// 0 at the lowest vertex of the model along the axis (0 x, 1 y, 2 z), 1 at the highest
	GroupLayer LayerFromHeight(const std::vector<GroupMesh>& meshes, int axis);
	GroupLayer LayerFromSlope(const std::vector<GroupMesh>& meshes);   // how much it faces up
	GroupLayer LayerFromColor(const std::vector<GroupMesh>& meshes, int channel);
	GroupLayer LayerFromNoise(const std::vector<GroupMesh>& meshes, float size, float contrast);
	GroupLayer LayerFromMaterial(const std::vector<GroupMesh>& meshes, uint32_t slot);

	// Points spread evenly by area times density, over the whole mesh. An empty layer means 1
	struct SurfacePoint { glm::vec3 Position{ 0.0f }, Normal{ 0.0f, 1.0f, 0.0f }; float Size = 1.0f; };
	std::vector<SurfacePoint> SampleSurface(const std::vector<GroupMesh>& meshes, const GroupLayer& density, const GroupLayer& size,
		size_t count, uint32_t seed);
}
