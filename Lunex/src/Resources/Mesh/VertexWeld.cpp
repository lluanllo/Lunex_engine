#include "stpch.h"
#include "VertexWeld.h"

#include "meshoptimizer.h"

#include <bit>
#include <cmath>
#include <unordered_map>

namespace Lunex {

	namespace {
		constexpr float kNormal = 0.002f, kUv = 1e-5f, kColor = 0.002f, kWeight = 0.002f;
		constexpr float kTangentCos = 0.70710678f;
		constexpr int kMaxCandidates = 64;   // at one place (a mesh with all its vertices at the origin)

		template<typename V> bool Near(const V& a, const V& b, float e) {
			for (int i = 0; i < V::length(); i++) if (!(std::abs(a[i] - b[i]) <= e)) return false;
			return true;
		}

		uint64_t PlaceOf(const glm::vec3& p) {
			uint64_t hash = 1469598103934665603ull;
			for (int i = 0; i < 3; i++) hash = (hash ^ std::bit_cast<uint32_t>(p[i] + 0.0f)) * 1099511628211ull;   // (+0: -0 is 0)
			return hash ^ hash >> 29;
		}

		bool Mirrored(const Vertex& v) { return glm::dot(glm::cross(v.Normal, v.Tangent), v.Bitangent) < 0.0f; }

		// The entry of each vertex in a sparse shape (-1: it does not move)
		std::vector<std::vector<int>> EntriesOf(const ModelMeshData& mesh) {
			std::vector<std::vector<int>> entries;
			for (const MorphTarget& target : mesh.MorphTargets) {
				auto& of = entries.emplace_back(mesh.Vertices.size(), -1);
				for (size_t i = 0; i < target.Vertices.size(); i++) of[target.Vertices[i]] = static_cast<int>(i);
			}
			return entries;
		}

		struct Influences {
			const ModelMeshData& Mesh;
			std::pair<int, float> At(uint32_t v, int slot) const {
				if (slot < 4) return { Mesh.BoneIDs[v][slot], Mesh.BoneWeights[v][slot] };
				if (Mesh.BoneIDs2.empty()) return { 0, 0.0f };
				return { Mesh.BoneIDs2[v][slot - 4], Mesh.BoneWeights2[v][slot - 4] };
			}
			float WeightOf(uint32_t v, int bone) const {
				float sum = 0.0f;
				for (int s = 0; s < 8; s++) if (const auto [id, weight] = At(v, s); id == bone) sum += weight;
				return sum;
			}
			bool Same(uint32_t a, uint32_t b) const {
				if (Mesh.BoneIDs.empty()) return true;
				for (const uint32_t v : { a, b })
					for (int s = 0; s < 8; s++) {
						const auto [id, weight] = At(v, s);
						if (weight > kWeight && std::abs(WeightOf(a, id) - WeightOf(b, id)) > kWeight) return false;
					}
				return true;
			}
		};

		// `to`: where each vertex goes. `from`: the vertex each new one is made of
		void Reorder(ModelMeshData& mesh, const std::vector<uint32_t>& to, const std::vector<uint32_t>& from) {
			const auto take = [&](auto& values) {
				if (values.empty()) return;
				std::remove_reference_t<decltype(values)> out;
				out.reserve(from.size());
				for (uint32_t v : from) out.push_back(values[v]);
				values = std::move(out);
			};
			for (MorphTarget& target : mesh.MorphTargets) {
				MorphTarget out;
				out.Name = std::move(target.Name);
				out.DefaultWeight = target.DefaultWeight;
				for (size_t i = 0; i < target.Vertices.size(); i++) {
					const uint32_t v = target.Vertices[i];
					if (to[v] == UINT32_MAX || from[to[v]] != v) continue;   // the one it joined moves the same
					out.Vertices.push_back(to[v]);
					out.PositionDeltas.push_back(target.PositionDeltas[i]);
					out.NormalDeltas.push_back(target.NormalDeltas[i]);
				}
				target = std::move(out);
			}
			take(mesh.Vertices);
			take(mesh.BoneIDs); take(mesh.BoneWeights);
			take(mesh.BoneIDs2); take(mesh.BoneWeights2);
			for (uint32_t& index : mesh.Indices) index = to[index];
		}
	}

	bool WeldVertices(ModelMeshData& mesh) {
		const auto& vertices = mesh.Vertices;
		const uint32_t count = static_cast<uint32_t>(vertices.size());
		for (uint32_t index : mesh.Indices) if (index >= count) return false;
		const auto shapes = EntriesOf(mesh);
		const Influences bones{ mesh };

		const auto same = [&](uint32_t a, uint32_t b) {
			const Vertex& x = vertices[a], &y = vertices[b];
			if (x.Position != y.Position || !Near(x.Normal, y.Normal, kNormal) || !Near(x.TexCoords, y.TexCoords, kUv) ||
				!Near(x.TexCoords1, y.TexCoords1, kUv) || !Near(x.Color, y.Color, kColor)) return false;
			if (glm::dot(x.Tangent, y.Tangent) < kTangentCos || Mirrored(x) != Mirrored(y) || !bones.Same(a, b)) return false;
			for (size_t s = 0; s < shapes.size(); s++) {
				const MorphTarget& target = mesh.MorphTargets[s];
				const int i = shapes[s][a], j = shapes[s][b];
				if (i < 0 && j < 0) continue;
				const glm::vec3 zero(0.0f);
				if (!Near(i < 0 ? zero : target.PositionDeltas[i], j < 0 ? zero : target.PositionDeltas[j], 1e-6f) ||
					!Near(i < 0 ? zero : target.NormalDeltas[i], j < 0 ? zero : target.NormalDeltas[j], kNormal)) return false;
			}
			return true;
		};

		// The new vertices at each place, one after another
		std::unordered_map<uint64_t, uint32_t> first;
		first.reserve(count);
		std::vector<uint32_t> to(count), from, next;
		std::vector<glm::vec3> tangents, bitangents;
		for (uint32_t v = 0; v < count; v++) {
			const auto [place, added] = first.try_emplace(PlaceOf(vertices[v].Position), static_cast<uint32_t>(from.size()));
			uint32_t found = UINT32_MAX;
			if (!added) {
				int tried = 0;
				for (uint32_t c = place->second; c != UINT32_MAX && tried < kMaxCandidates; c = next[c], tried++)
					if (same(from[c], v)) { found = c; break; }
			}
			if (found == UINT32_MAX) {
				found = static_cast<uint32_t>(from.size());
				from.push_back(v);
				next.push_back(added ? UINT32_MAX : place->second);
				place->second = found;
				tangents.push_back(glm::vec3(0.0f));
				bitangents.push_back(glm::vec3(0.0f));
			}
			to[v] = found;
			tangents[found] += vertices[v].Tangent;
			bitangents[found] += vertices[v].Bitangent;
		}
		if (from.size() == count) return false;

		Reorder(mesh, to, from);
		for (size_t v = 0; v < from.size(); v++) {
			const float t = glm::length(tangents[v]), b = glm::length(bitangents[v]);
			if (t > 1e-6f) mesh.Vertices[v].Tangent = tangents[v] / t;
			if (b > 1e-6f) mesh.Vertices[v].Bitangent = bitangents[v] / b;
		}
		size_t kept = 0;
		for (size_t i = 0; i + 2 < mesh.Indices.size(); i += 3) {
			const uint32_t a = mesh.Indices[i], b = mesh.Indices[i + 1], c = mesh.Indices[i + 2];
			if (a == b || b == c || a == c) continue;
			mesh.Indices[kept++] = a; mesh.Indices[kept++] = b; mesh.Indices[kept++] = c;
		}
		mesh.Indices.resize(kept);
		return true;
	}

	void OptimizeVertexOrder(ModelMeshData& mesh) {
		const size_t count = mesh.Vertices.size();
		if (mesh.Indices.empty() || mesh.Indices.size() % 3) return;
		std::vector<uint32_t> indices(mesh.Indices.size()), to(count);
		meshopt_optimizeVertexCache(indices.data(), mesh.Indices.data(), indices.size(), count);
		mesh.Indices = std::move(indices);
		// (vertices no triangle uses are left out)
		const size_t used = meshopt_optimizeVertexFetchRemap(to.data(), mesh.Indices.data(), mesh.Indices.size(), count);
		std::vector<uint32_t> from(used);
		for (uint32_t v = 0; v < count; v++) if (to[v] != UINT32_MAX) from[to[v]] = v;
		Reorder(mesh, to, from);
	}

}
