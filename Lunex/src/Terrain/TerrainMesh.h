#pragma once

/**
 * @file TerrainMesh.h
 * @brief The model of a heightfield: one submesh per square chunk of samples, so a brush stroke
 * rebuilds only the chunks it touched (and the renderers cull and cache them one by one). Chunks
 * share their border samples; normals come from the whole heightfield, so there are no seams.
 *
 * UVs go from 0 to 1 across the terrain (v up towards -Z, like the engine's plane).
 */

#include "Core/Core.h"
#include "Heightfield.h"

#include <vector>

namespace Lunex {
	class Model;
	class Mesh;
	struct Vertex;
}

namespace Lunex::Terrain {

	class TerrainMesh {
	public:
		static constexpr int kChunkCells = 64;   // cells per side of a chunk

		// Brings the model up to date with the heights (`dirty`: the samples that changed). True when
		// the model is a new object
		bool Update(const Heightfield& heights, const SampleRect& dirty);
		const Ref<Model>& GetModel() const { return m_Model; }

	private:
		static void BuildChunk(const Heightfield& heights, int cx, int cz, std::vector<Vertex>& vertices, std::vector<uint32_t>& indices);

		std::vector<Ref<Mesh>> m_Chunks;   // row by row
		int m_ChunksPerSide = 0;
		uint32_t m_Resolution = 0;
		float m_Size = 0.0f;
		Ref<Model> m_Model;
	};

}
