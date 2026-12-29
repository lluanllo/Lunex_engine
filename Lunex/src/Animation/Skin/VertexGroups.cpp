#include "stpch.h"
#include "VertexGroups.h"

#include "Resources/Mesh/Model.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace Lunex::Anim {

	namespace {
		float Rand01(uint32_t& state) {
			state ^= state << 13; state ^= state >> 17; state ^= state << 5;
			return static_cast<float>(state & 0xFFFFFF) / static_cast<float>(0x1000000);
		}

		GroupLayer Layer(const std::vector<GroupMesh>& meshes, float value = 0.0f) {
			GroupLayer out;
			for (const GroupMesh& m : meshes) out.emplace_back(m.Positions.size(), value);
			return out;
		}

		float Lattice(const glm::ivec3& c) {
			uint32_t h = static_cast<uint32_t>(c.x) * 73856093u ^ static_cast<uint32_t>(c.y) * 19349663u ^ static_cast<uint32_t>(c.z) * 83492791u;
			h = (h ^ (h >> 13)) * 1274126177u;
			return static_cast<float>((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
		}
		float Noise(const glm::vec3& p) {
			const glm::ivec3 c = glm::ivec3(glm::floor(p));
			glm::vec3 f = p - glm::floor(p);
			f = f * f * (3.0f - 2.0f * f);
			float v[2];
			for (int z = 0; z < 2; z++) {
				const float a = glm::mix(Lattice(c + glm::ivec3(0, 0, z)), Lattice(c + glm::ivec3(1, 0, z)), f.x);
				const float b = glm::mix(Lattice(c + glm::ivec3(0, 1, z)), Lattice(c + glm::ivec3(1, 1, z)), f.x);
				v[z] = glm::mix(a, b, f.y);
			}
			return glm::mix(v[0], v[1], f.z);
		}
	}

	std::vector<GroupMesh> GroupMeshes(const Model& model) {
		std::vector<GroupMesh> out;
		const auto& slots = model.GetSubmeshMaterialIndices();
		for (size_t m = 0; m < model.GetMeshes().size(); m++) {
			const Mesh& mesh = *model.GetMeshes()[m];
			GroupMesh& g = out.emplace_back();
			for (const Vertex& v : mesh.GetVertices()) { g.Positions.push_back(v.Position); g.Normals.push_back(v.Normal); g.Colors.push_back(v.Color); }
			g.Indices = &mesh.GetIndices();
			g.MaterialSlot = m < slots.size() ? slots[m] : 0;
		}
		return out;
	}

	std::vector<size_t> VertexCounts(const Model& model) {
		std::vector<size_t> counts;
		for (const auto& mesh : model.GetMeshes()) counts.push_back(mesh->GetVertices().size());
		return counts;
	}

	std::vector<size_t> VertexCounts(const std::vector<GroupMesh>& meshes) {
		std::vector<size_t> counts;
		for (const GroupMesh& m : meshes) counts.push_back(m.Positions.size());
		return counts;
	}

	bool Fits(const SkinWeights& weights, const std::vector<size_t>& vertices) {
		if (weights.Meshes.size() != vertices.size()) return false;
		for (size_t m = 0; m < vertices.size(); m++) if (weights.Meshes[m].size() != vertices[m]) return false;
		return true;
	}

	bool Fits(const SkinWeights& weights, const Model& model) { return Fits(weights, VertexCounts(model)); }

	void Shape(SkinWeights& weights, const std::vector<size_t>& vertices) {
		if (!weights.Meshes.empty()) return;
		weights.Meshes.resize(vertices.size());
		for (size_t m = 0; m < vertices.size(); m++) weights.Meshes[m].resize(vertices[m]);
	}

	std::vector<float> GroupValues(const SkinWeights& weights, size_t mesh, const std::string& group, bool invert, size_t vertices) {
		if (group.empty()) return std::vector<float>(vertices, 1.0f);
		const int g = weights.FindGroup(group);
		if (g < 0 || mesh >= weights.Meshes.size() || weights.Meshes[mesh].size() != vertices) return std::vector<float>(vertices, 0.0f);
		std::vector<float> values(vertices, 0.0f);
		for (size_t v = 0; v < vertices; v++) {
			values[v] = weights.Get(mesh, v, g);
			if (invert) values[v] = 1.0f - values[v];
		}
		return values;
	}

	GroupLayer GroupValues(const SkinWeights& weights, const std::vector<size_t>& vertices, const std::string& group, bool invert) {
		GroupLayer out;
		for (size_t m = 0; m < vertices.size(); m++) out.push_back(GroupValues(weights, m, group, invert, vertices[m]));
		return out;
	}

	GroupLayer ReadGroup(const SkinWeights& weights, int group) {
		GroupLayer out;
		for (size_t m = 0; m < weights.Meshes.size(); m++) {
			auto& values = out.emplace_back(weights.Meshes[m].size(), 0.0f);
			for (size_t v = 0; v < values.size(); v++) values[v] = weights.Get(m, v, group);
		}
		return out;
	}

	void WriteGroup(SkinWeights& weights, int group, const GroupLayer& values) {
		for (size_t m = 0; m < values.size() && m < weights.Meshes.size(); m++)
			for (size_t v = 0; v < values[m].size(); v++) weights.Set(m, v, group, values[m][v]);
	}

	std::string FreeGroupName(const SkinWeights& weights, const std::string& base) {
		std::string name = base;
		for (int i = 1; weights.FindGroup(name) >= 0; i++) {
			char suffix[16];
			std::snprintf(suffix, sizeof(suffix), ".%03d", i);
			name = base + suffix;
		}
		return name;
	}

	int CopyGroup(SkinWeights& weights, int group) {
		if (group < 0 || group >= static_cast<int>(weights.Groups.size())) return -1;
		const GroupLayer values = ReadGroup(weights, group);
		const int copy = weights.AddGroup(FreeGroupName(weights, weights.Groups[static_cast<size_t>(group)] + "_copy"));
		WriteGroup(weights, copy, values);
		return copy;
	}

	void ReorderGroups(SkinWeights& weights, std::vector<uint8_t>& locked, const std::vector<int>& order) {
		locked.resize(weights.Groups.size(), 0);
		std::vector<int> to(weights.Groups.size(), -1);
		std::vector<std::string> groups;
		std::vector<uint8_t> locks;
		for (const int old : order) {
			if (old < 0 || old >= static_cast<int>(to.size()) || to[old] >= 0) continue;
			to[old] = static_cast<int>(groups.size());
			groups.push_back(weights.Groups[old]);
			locks.push_back(locked[old]);
		}
		for (auto& mesh : weights.Meshes)
			for (auto& vertex : mesh) {
				VertexWeights kept;
				for (const Influence& i : vertex)
					if (i.Group >= 0 && i.Group < static_cast<int>(to.size()) && to[i.Group] >= 0) kept.push_back({ to[i.Group], i.Weight });
				vertex = std::move(kept);
			}
		weights.Groups = std::move(groups);
		locked = std::move(locks);
	}

	void KeepOtherGroups(SkinWeights& made, const SkinWeights& before) {
		for (size_t g = 0; g < before.Groups.size(); g++) {
			if (made.FindGroup(before.Groups[g]) >= 0) continue;
			const int added = made.AddGroup(before.Groups[g]);
			for (size_t m = 0; m < made.Meshes.size() && m < before.Meshes.size(); m++) {
				if (made.Meshes[m].size() != before.Meshes[m].size()) continue;
				for (size_t v = 0; v < made.Meshes[m].size(); v++) made.Set(m, v, added, before.Get(m, v, static_cast<int>(g)));
			}
		}
	}

	void SmoothLayer(GroupLayer& values, const std::vector<GroupMesh>& meshes, int iterations) {
		if (values.size() != meshes.size()) return;
		// One point for the vertices at the same place (split by UVs or flat faces), of every submesh
		std::map<std::tuple<float, float, float>, size_t> places;
		std::vector<std::vector<size_t>> point(meshes.size());
		for (size_t m = 0; m < meshes.size(); m++)
			for (const glm::vec3& p : meshes[m].Positions) point[m].push_back(places.try_emplace({ p.x, p.y, p.z }, places.size()).first->second);
		std::vector<std::vector<size_t>> ring(places.size());
		for (size_t m = 0; m < meshes.size(); m++) {
			if (!meshes[m].Indices) continue;
			const auto& indices = *meshes[m].Indices;
			for (size_t i = 0; i + 2 < indices.size(); i += 3)
				for (int k = 0; k < 3; k++) {
					const uint32_t a = indices[i + k], b = indices[i + (k + 1) % 3];
					if (a >= point[m].size() || b >= point[m].size()) continue;
					ring[point[m][a]].push_back(point[m][b]);
					ring[point[m][b]].push_back(point[m][a]);
				}
		}
		std::vector<float> now(places.size(), 0.0f), next;
		for (size_t m = 0; m < meshes.size(); m++)
			for (size_t v = 0; v < values[m].size() && v < point[m].size(); v++) now[point[m][v]] = std::max(now[point[m][v]], values[m][v]);
		for (int it = 0; it < iterations; it++) {
			next = now;
			for (size_t p = 0; p < now.size(); p++) {
				if (ring[p].empty()) continue;
				float sum = 0.0f;
				for (const size_t n : ring[p]) sum += now[n];
				next[p] = 0.5f * (now[p] + sum / static_cast<float>(ring[p].size()));
			}
			now.swap(next);
		}
		for (size_t m = 0; m < meshes.size(); m++)
			for (size_t v = 0; v < values[m].size() && v < point[m].size(); v++) values[m][v] = now[point[m][v]];
	}

	GroupLayer LayerFromHeight(const std::vector<GroupMesh>& meshes, int axis) {
		axis = std::clamp(axis, 0, 2);
		float lo = 1e30f, hi = -1e30f;
		for (const GroupMesh& m : meshes) for (const glm::vec3& p : m.Positions) { lo = std::min(lo, p[axis]); hi = std::max(hi, p[axis]); }
		GroupLayer out = Layer(meshes);
		for (size_t m = 0; m < meshes.size(); m++)
			for (size_t v = 0; v < out[m].size(); v++) out[m][v] = hi - lo > 1e-6f ? (meshes[m].Positions[v][axis] - lo) / (hi - lo) : 1.0f;
		return out;
	}

	GroupLayer LayerFromSlope(const std::vector<GroupMesh>& meshes) {
		GroupLayer out = Layer(meshes);
		for (size_t m = 0; m < meshes.size(); m++)
			for (size_t v = 0; v < out[m].size() && v < meshes[m].Normals.size(); v++) {
				const glm::vec3& n = meshes[m].Normals[v];
				const float length = glm::length(n);
				out[m][v] = length > 1e-8f ? std::clamp(n.y / length, 0.0f, 1.0f) : 0.0f;
			}
		return out;
	}

	GroupLayer LayerFromColor(const std::vector<GroupMesh>& meshes, int channel) {
		GroupLayer out = Layer(meshes);
		for (size_t m = 0; m < meshes.size(); m++)
			for (size_t v = 0; v < out[m].size() && v < meshes[m].Colors.size(); v++) out[m][v] = std::clamp(meshes[m].Colors[v][std::clamp(channel, 0, 3)], 0.0f, 1.0f);
		return out;
	}

	GroupLayer LayerFromNoise(const std::vector<GroupMesh>& meshes, float size, float contrast) {
		GroupLayer out = Layer(meshes);
		for (size_t m = 0; m < meshes.size(); m++)
			for (size_t v = 0; v < out[m].size(); v++)
				out[m][v] = std::clamp((Noise(meshes[m].Positions[v] / std::max(size, 1e-4f)) - 0.5f) * contrast + 0.5f, 0.0f, 1.0f);
		return out;
	}

	GroupLayer LayerFromMaterial(const std::vector<GroupMesh>& meshes, uint32_t slot) {
		GroupLayer out;
		for (const GroupMesh& m : meshes) out.emplace_back(m.Positions.size(), m.MaterialSlot == slot ? 1.0f : 0.0f);
		return out;
	}

	std::vector<SurfacePoint> SampleSurface(const std::vector<GroupMesh>& meshes, const GroupLayer& density, const GroupLayer& size,
		size_t count, uint32_t seed) {
		struct Triangle { size_t Mesh; uint32_t A, B, C; float Most; };
		std::vector<Triangle> triangles;
		std::vector<double> sums;
		double total = 0.0;
		const auto value = [](const GroupLayer& layer, size_t m, uint32_t v) { return m < layer.size() && v < layer[m].size() ? layer[m][v] : 1.0f; };
		for (size_t m = 0; m < meshes.size(); m++) {
			const GroupMesh& mesh = meshes[m];
			if (!mesh.Indices) continue;
			const auto& indices = *mesh.Indices;
			for (size_t i = 0; i + 2 < indices.size(); i += 3) {
				const uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
				if (a >= mesh.Positions.size() || b >= mesh.Positions.size() || c >= mesh.Positions.size()) continue;
				const float most = std::max({ value(density, m, a), value(density, m, b), value(density, m, c) });
				const float area = 0.5f * glm::length(glm::cross(mesh.Positions[b] - mesh.Positions[a], mesh.Positions[c] - mesh.Positions[a]));
				if (!(area * most > 0.0f)) continue;
				total += static_cast<double>(area) * most;
				triangles.push_back({ m, a, b, c, most });
				sums.push_back(total);
			}
		}
		std::vector<SurfacePoint> out;
		if (triangles.empty()) return out;
		out.reserve(count);
		uint32_t state = seed ? seed : 0x9E3779B9u;
		// (a triangle by area times its largest value, then the point is kept by its own: a few tries each)
		for (size_t tries = 0; out.size() < count && tries < count * 8; tries++) {
			const double at = static_cast<double>(Rand01(state)) * total;
			const Triangle& t = triangles[std::min(static_cast<size_t>(std::upper_bound(sums.begin(), sums.end(), at) - sums.begin()), triangles.size() - 1)];
			const float root = std::sqrt(Rand01(state)), r = Rand01(state);
			const float u = 1.0f - root, v = root * (1.0f - r), w = root * r;
			if (Rand01(state) * t.Most >= u * value(density, t.Mesh, t.A) + v * value(density, t.Mesh, t.B) + w * value(density, t.Mesh, t.C)) continue;
			const GroupMesh& mesh = meshes[t.Mesh];
			SurfacePoint p;
			p.Position = u * mesh.Positions[t.A] + v * mesh.Positions[t.B] + w * mesh.Positions[t.C];
			glm::vec3 n(0.0f);
			if (mesh.Normals.size() == mesh.Positions.size()) n = u * mesh.Normals[t.A] + v * mesh.Normals[t.B] + w * mesh.Normals[t.C];
			if (glm::dot(n, n) < 1e-12f) n = glm::cross(mesh.Positions[t.B] - mesh.Positions[t.A], mesh.Positions[t.C] - mesh.Positions[t.A]);
			p.Normal = glm::normalize(n);
			p.Size = u * value(size, t.Mesh, t.A) + v * value(size, t.Mesh, t.B) + w * value(size, t.Mesh, t.C);
			out.push_back(p);
		}
		return out;
	}
}
