#include "stpch.h"
#include "GasSolids.h"

#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	bool TriangleTouchesCell(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::ivec3& cell) {
		// Separating axes (Akenine-Moller): the sides of the cube, the plane of the triangle, the cross products of the edges
		const glm::vec3 middle = glm::vec3(cell) + 0.5f;
		const glm::vec3 v[3] = { a - middle, b - middle, c - middle };
		const glm::vec3 lo = glm::min(v[0], glm::min(v[1], v[2])), hi = glm::max(v[0], glm::max(v[1], v[2]));
		if (glm::any(glm::greaterThan(lo, glm::vec3(0.5f))) || glm::any(glm::lessThan(hi, glm::vec3(-0.5f)))) return false;
		const auto apart = [&](const glm::vec3& axis) {
			const float p0 = glm::dot(v[0], axis), p1 = glm::dot(v[1], axis), p2 = glm::dot(v[2], axis);
			const float r = 0.5f * (std::abs(axis.x) + std::abs(axis.y) + std::abs(axis.z));
			return std::min(p0, std::min(p1, p2)) > r || std::max(p0, std::max(p1, p2)) < -r;
		};
		const glm::vec3 e[3] = { v[1] - v[0], v[2] - v[1], v[0] - v[2] };
		if (apart(glm::cross(e[0], e[1]))) return false;
		for (const glm::vec3& edge : e)
			if (apart({ 0.0f, -edge.z, edge.y }) || apart({ edge.z, 0.0f, -edge.x }) || apart({ -edge.y, edge.x, 0.0f })) return false;
		return true;
	}

	void AddSolidTriangle(std::vector<uint32_t>& bits, const glm::ivec3& cells, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
		const glm::vec3 lo = glm::min(a, glm::min(b, c)), hi = glm::max(a, glm::max(b, c));
		if (glm::any(glm::lessThan(hi, glm::vec3(0.0f))) || glm::any(glm::greaterThan(lo, glm::vec3(cells)))) return;
		const glm::ivec3 from = glm::clamp(glm::ivec3(glm::floor(glm::max(lo, glm::vec3(0.0f)))), glm::ivec3(0), cells - 1);
		const glm::ivec3 to = glm::clamp(glm::ivec3(glm::floor(glm::min(hi, glm::vec3(cells)))), glm::ivec3(0), cells - 1);
		for (int z = from.z; z <= to.z; z++)
			for (int y = from.y; y <= to.y; y++)
				for (int x = from.x; x <= to.x; x++) {
					const uint32_t i = static_cast<uint32_t>((z * cells.y + y) * cells.x + x);
					uint32_t& word = bits[i >> 5];
					if (!(word >> (i & 31) & 1u) && TriangleTouchesCell(a, b, c, { x, y, z })) word |= 1u << (i & 31);
				}
	}

	std::vector<uint32_t> VoxelizeSolids(const std::vector<GasSolidMesh>& meshes, const glm::ivec3& cells) {
		std::vector<uint32_t> bits((static_cast<size_t>(cells.x) * cells.y * cells.z + 31) / 32, 0u);
		std::vector<glm::vec3> points;
		for (const GasSolidMesh& item : meshes)
			for (const auto& mesh : item.Source->GetMeshes()) {
				if (mesh->IsSkinned() || mesh->IsDynamic()) continue;
				const auto& vertices = mesh->GetVertices();
				const auto& indices = mesh->GetIndices();
				points.resize(vertices.size());
				for (size_t i = 0; i < vertices.size(); i++) points[i] = glm::vec3(item.ToCells * glm::vec4(vertices[i].Position, 1.0f));
				for (size_t i = 0; i + 2 < indices.size(); i += 3)
					AddSolidTriangle(bits, cells, points[indices[i]], points[indices[i + 1]], points[indices[i + 2]]);
			}
		return bits;
	}

}
