#include "stpch.h"
#include "TerrainMesh.h"

#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"

#include <algorithm>

namespace Lunex::Terrain {

	bool TerrainMesh::Update(const Heightfield& heights, const SampleRect& dirty) {
		const int cells = static_cast<int>(heights.GetResolution()) - 1;
		const int perSide = (cells + kChunkCells - 1) / kChunkCells;
		const bool layout = !m_Model || heights.GetResolution() != m_Resolution || heights.GetSize() != m_Size;
		if (!layout && dirty.IsEmpty()) return false;

		if (layout) {
			m_Resolution = heights.GetResolution();
			m_Size = heights.GetSize();
			m_ChunksPerSide = perSide;
			m_Chunks.assign(static_cast<size_t>(perSide) * perSide, nullptr);
		}
		// A sample moves the normals of its neighbours too
		const SampleRect touched = layout ? heights.All() : dirty.Grown(1, static_cast<int>(m_Resolution));
		const glm::ivec2 first = glm::max((touched.Min - 1) / kChunkCells, glm::ivec2(0));
		const glm::ivec2 last = glm::min(touched.Max / kChunkCells, glm::ivec2(perSide - 1));
		for (int cz = first.y; cz <= last.y; cz++)
			for (int cx = first.x; cx <= last.x; cx++)
				m_Chunks[static_cast<size_t>(cz) * perSide + cx] = BuildChunk(heights, cx, cz);

		// A new model: whoever holds the old one (geometry nodes reading it) sees the change
		m_Model = Model::CreateFromMeshes(m_Chunks);
		return true;
	}

	Ref<Mesh> TerrainMesh::BuildChunk(const Heightfield& heights, int cx, int cz) const {
		const int last = static_cast<int>(heights.GetResolution()) - 1;
		const int x0 = cx * kChunkCells, z0 = cz * kChunkCells;
		const int x1 = std::min(x0 + kChunkCells, last), z1 = std::min(z0 + kChunkCells, last);
		const int width = x1 - x0 + 1, depth = z1 - z0 + 1;
		const float inv = 1.0f / static_cast<float>(last);

		std::vector<Vertex> vertices;
		vertices.reserve(static_cast<size_t>(width) * depth);
		for (int z = z0; z <= z1; z++)
			for (int x = x0; x <= x1; x++) {
				Vertex v;
				const glm::vec2 xz = heights.SampleToLocal(static_cast<float>(x), static_cast<float>(z));
				v.Position = glm::vec3(xz.x, heights.At(x, z), xz.y);
				v.Normal = heights.NormalAt(x, z);
				v.TexCoords = glm::vec2(x * inv, 1.0f - z * inv);
				// Along u (+X) on the surface; v runs towards -Z
				v.Tangent = glm::normalize(glm::vec3(v.Normal.y, -v.Normal.x, 0.0f));
				v.Bitangent = glm::normalize(glm::cross(v.Normal, v.Tangent));
				vertices.push_back(v);
			}

		std::vector<uint32_t> indices;
		indices.reserve(static_cast<size_t>(width - 1) * (depth - 1) * 6);
		for (int z = 0; z + 1 < depth; z++)
			for (int x = 0; x + 1 < width; x++) {
				const uint32_t a = static_cast<uint32_t>(z * width + x), b = a + 1, d = a + static_cast<uint32_t>(width), c = d + 1;
				// Counter-clockwise seen from above
				indices.insert(indices.end(), { d, c, b, b, a, d });
			}
		return CreateRef<Mesh>(vertices, indices);
	}

}
