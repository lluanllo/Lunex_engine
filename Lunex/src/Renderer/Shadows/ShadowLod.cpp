#include "stpch.h"
#include "ShadowLod.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace Lunex {

	namespace {
		constexpr size_t kMinTriangles = 2048;   // smaller meshes: not worth a second index buffer
		constexpr float kCellsAcross = 64.0f;    // cells along the longest side of the mesh
		constexpr float kMaxKept = 0.6f;         // the coarse copy must drop at least 40% of the triangles

		uint64_t TriangleKey(uint32_t a, uint32_t b, uint32_t c) {
			// Rotated so the smallest comes first: the same triangle, same winding, same key
			if (b < a && b < c) { const uint32_t t = a; a = b; b = c; c = t; }
			else if (c < a && c < b) { const uint32_t t = c; c = b; b = a; a = t; }
			return (static_cast<uint64_t>(a) * 0x9e3779b97f4a7c15ull) ^ (static_cast<uint64_t>(b) * 0xc2b2ae3d27d4eb4full) ^ (static_cast<uint64_t>(c) * 0x165667b19e3779f9ull);
		}
	}

	ShadowLod BuildShadowLod(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices) {
		ShadowLod lod;
		if (indices.size() / 3 < kMinTriangles || vertices.empty()) return lod;
		glm::vec3 lo(1e30f), hi(-1e30f);
		for (const Vertex& v : vertices) { lo = glm::min(lo, v.Position); hi = glm::max(hi, v.Position); }
		const float longest = std::max({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z });
		if (!(longest > 0.0f)) return lod;
		const float cell = longest / kCellsAcross;

		// One vertex per cell: the first found in it
		std::unordered_map<uint64_t, uint32_t> cells;
		cells.reserve(vertices.size());
		std::vector<uint32_t> remap(vertices.size());
		for (uint32_t i = 0; i < vertices.size(); i++) {
			const glm::uvec3 c = glm::uvec3(glm::clamp((vertices[i].Position - lo) / cell, glm::vec3(0.0f), glm::vec3(kCellsAcross)));
			const uint64_t key = static_cast<uint64_t>(c.x) | static_cast<uint64_t>(c.y) << 21 | static_cast<uint64_t>(c.z) << 42;
			remap[i] = cells.emplace(key, i).first->second;
		}

		std::unordered_set<uint64_t> seen;
		seen.reserve(indices.size() / 3);
		lod.Indices.reserve(indices.size() / 2);
		for (size_t t = 0; t + 2 < indices.size(); t += 3) {
			if (indices[t] >= vertices.size() || indices[t + 1] >= vertices.size() || indices[t + 2] >= vertices.size()) continue;
			const uint32_t a = remap[indices[t]], b = remap[indices[t + 1]], c = remap[indices[t + 2]];
			if (a == b || b == c || a == c) continue;   // collapsed into a line or a point
			if (!seen.insert(TriangleKey(a, b, c)).second) continue;
			lod.Indices.insert(lod.Indices.end(), { a, b, c });
		}
		if (lod.Indices.size() > static_cast<size_t>(static_cast<float>(indices.size()) * kMaxKept)) return {};
		// A vertex moves to another one of its cell: at most the cell's diagonal
		lod.Cell = cell * 1.7320508f;
		return lod;
	}

	float ModelScale(const glm::mat4& model) {
		return std::sqrt(std::max({ glm::dot(glm::vec3(model[0]), glm::vec3(model[0])), glm::dot(glm::vec3(model[1]), glm::vec3(model[1])),
			glm::dot(glm::vec3(model[2]), glm::vec3(model[2])) }));
	}

}
