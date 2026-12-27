#include "stpch.h"
#include "TerrainMesh.h"

#include "Core/JobSystem/JobSystem.h"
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
		// The vertices on every core; the meshes, which go to the GPU, here
		struct Chunk { std::vector<Vertex> Vertices; std::vector<uint32_t> Indices; };
		const int wide = last.x - first.x + 1, count = wide * (last.y - first.y + 1);
		std::vector<Chunk> chunks(static_cast<size_t>(count));
		const auto build = [&](uint32_t i) { BuildChunk(heights, first.x + static_cast<int>(i) % wide, first.y + static_cast<int>(i) / wide, chunks[i].Vertices, chunks[i].Indices); };
		if (count > 3 && JobSystem::IsInitialized()) JobSystem::Get().Wait(JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(count), build, 1));
		else for (int i = 0; i < count; i++) build(static_cast<uint32_t>(i));
		for (int i = 0; i < count; i++) {
			m_Chunks[static_cast<size_t>(first.y + i / wide) * perSide + first.x + i % wide] = CreateRef<Mesh>(chunks[i].Vertices, chunks[i].Indices);
			chunks[i] = {};
		}

		// A new model: whoever holds the old one (geometry nodes reading it) sees the change
		m_Model = Model::CreateFromMeshes(m_Chunks);
		return true;
	}

	void TerrainMesh::BuildChunk(const Heightfield& heights, int cx, int cz, std::vector<Vertex>& vertices, std::vector<uint32_t>& indices) {
		const int last = static_cast<int>(heights.GetResolution()) - 1;
		const int x0 = cx * kChunkCells, z0 = cz * kChunkCells;
		const int x1 = std::min(x0 + kChunkCells, last), z1 = std::min(z0 + kChunkCells, last);
		const int width = x1 - x0 + 1, depth = z1 - z0 + 1;
		const float inv = 1.0f / static_cast<float>(last);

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

		indices.reserve(static_cast<size_t>(width - 1) * (depth - 1) * 6);
		for (int z = 0; z + 1 < depth; z++)
			for (int x = 0; x + 1 < width; x++) {
				const uint32_t a = static_cast<uint32_t>(z * width + x), b = a + 1, d = a + static_cast<uint32_t>(width), c = d + 1;
				// Counter-clockwise seen from above
				indices.insert(indices.end(), { d, c, b, b, a, d });
			}
	}

}
