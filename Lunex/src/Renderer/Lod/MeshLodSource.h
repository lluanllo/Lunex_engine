#pragma once

/**
 * @file MeshLodSource.h
 * @brief What the levels of detail of a mesh are built from (MeshLods, MeshClusters), copied out of it.
 */

#include "MeshLods.h"
#include "Resources/Mesh/Mesh.h"

namespace Lunex {

	inline LodSource LodSourceOf(const Mesh& mesh) {
		LodSource source;
		const std::vector<Vertex>& vertices = mesh.GetVertices();
		source.Positions.reserve(vertices.size());
		source.Normals.reserve(vertices.size());
		source.UVs.reserve(vertices.size());
		for (const Vertex& v : vertices) {
			source.Positions.push_back(v.Position);
			source.Normals.push_back(v.Normal);
			source.UVs.push_back(v.TexCoords);
		}
		if (mesh.IsSkinned()) {
			source.BoneIDs = mesh.GetBoneIDs(); source.BoneWeights = mesh.GetBoneWeights();
			source.BoneIDs2 = mesh.GetBoneIDs2(); source.BoneWeights2 = mesh.GetBoneWeights2();
		}
		source.Indices = mesh.GetIndices();
		return source;
	}

}
