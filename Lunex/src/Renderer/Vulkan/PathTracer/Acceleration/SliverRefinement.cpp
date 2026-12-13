#include "stpch.h"
#include "SliverRefinement.h"

#include "Resources/Mesh/Mesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace Lunex::PathTrace {

	// Long thin triangles across the axes have huge boxes full of nothing: every ray that crosses them tests the
	// triangle. Their long edges are cut in as many pieces as their own box asks for (the same on every triangle
	// that shares them: no T junctions) and a strip is sewn between them. Normals and tangents of the new vertices
	// are not normalized, so that everything interpolates as before: the surface is the same.
	// Returns whether something changed
	bool RefineSlivers(const Mesh& mesh, std::vector<Vertex>& V, std::vector<uint32_t>& I) {
		const auto& sv = mesh.GetVertices();
		const auto& si = mesh.GetIndices();
		const size_t triangles = si.size() / 3;
		if (triangles < 2 || triangles > 4000000) return false;
		const glm::vec3 size = mesh.GetAABBMax() - mesh.GetAABBMin();
		const float root = 2.0f * (size.x * size.y + size.y * size.z + size.z * size.x);
		if (!(root > 1e-12f)) return false;
		auto boxOf = [](const glm::vec3& d) { return 2.0f * (d.x * d.y + d.y * d.z + d.z * d.x); };
		auto thin = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, float& box) {
			box = boxOf(glm::max(a, glm::max(b, c)) - glm::min(a, glm::min(b, c)));
			return box > 12.0f * glm::length(glm::cross(b - a, c - a));
		};
		// Worth a look? (what is saved has to matter next to the whole object)
		float least = root * 2e-4f;
		double waste = 0.0;
		for (size_t t = 0; t < triangles; t++) {
			float box;
			if (thin(sv[si[t * 3]].Position, sv[si[t * 3 + 1]].Position, sv[si[t * 3 + 2]].Position, box) && box > 2.0f * least) waste += box;
		}
		if (waste < root * 0.5) return false;

		// Vertices at the same place (seams): one name
		struct Place { uint32_t x, y, z; bool operator==(const Place& o) const { return x == o.x && y == o.y && z == o.z; } };
		struct PlaceHash { size_t operator()(const Place& p) const { return (p.x * 73856093u) ^ (p.y * 19349663u) ^ (p.z * 83492791u); } };
		std::unordered_map<Place, uint32_t, PlaceHash> places;
		places.reserve(sv.size());
		std::vector<uint32_t> name(sv.size());
		for (size_t i = 0; i < sv.size(); i++) {
			const glm::vec3 q = sv[i].Position + 0.0f;   // (-0 = 0)
			Place key;
			std::memcpy(&key, &q, sizeof(key));
			name[i] = places.emplace(key, static_cast<uint32_t>(places.size())).first->second;
		}
		auto edgeKey = [](uint32_t a, uint32_t b) { return a < b ? (static_cast<uint64_t>(a) << 32) | b : (static_cast<uint64_t>(b) << 32) | a; };
		std::unordered_set<uint64_t> marked;                // long edges of thin triangles
		for (size_t t = 0; t < triangles; t++) {
			const uint32_t* i = &si[t * 3];
			float box;
			if (!thin(sv[i[0]].Position, sv[i[1]].Position, sv[i[2]].Position, box)) continue;
			for (int k = 0; k < 3; k++)
				if (boxOf(glm::abs(sv[i[k]].Position - sv[i[(k + 1) % 3]].Position)) > least) marked.insert(edgeKey(name[i[k]], name[i[(k + 1) % 3]]));
		}
		auto pieces = [&](uint32_t a, uint32_t b) {
			if (!marked.count(edgeKey(name[a], name[b]))) return 1;
			return std::clamp(static_cast<int>(std::ceil(std::sqrt(boxOf(glm::abs(sv[a].Position - sv[b].Position)) / least))), 1, 64);
		};
		// Within the budget: bigger pieces until it fits
		const size_t most = triangles + std::min<size_t>(triangles * 32, 800000);
		for (int tries = 0; tries < 12; tries++, least *= 2.0f) {
			size_t total = 0;
			for (size_t t = 0; t < triangles; t++) total += pieces(si[t * 3], si[t * 3 + 1]) + pieces(si[t * 3 + 1], si[t * 3 + 2]) + pieces(si[t * 3 + 2], si[t * 3]) - 2;
			if (total <= most) break;
		}

		V = sv;
		I.clear();
		I.reserve(si.size() * 2);
		std::unordered_map<uint64_t, uint32_t> chains;       // pair of vertices -> first new one (the others follow)
		auto chain = [&](uint32_t from, uint32_t to, std::vector<uint32_t>& out) {
			const int n = pieces(from, to);
			out.clear();
			out.push_back(from);
			if (n > 1) {
				// Always computed in the same direction: both sides of a seam get the same places
				const bool flip = name[from] > name[to];
				const uint32_t a = flip ? to : from, b = flip ? from : to;
				auto it = chains.find((static_cast<uint64_t>(a) << 32) | b);
				if (it == chains.end()) {
					it = chains.emplace((static_cast<uint64_t>(a) << 32) | b, static_cast<uint32_t>(V.size())).first;
					for (int k = 1; k < n; k++) {
						const float f = static_cast<float>(k) / static_cast<float>(n);
						const Vertex va = V[a], vb = V[b];
						Vertex m = va;
						m.Position = va.Position + (vb.Position - va.Position) * f;
						m.Normal = va.Normal + (vb.Normal - va.Normal) * f;
						m.TexCoords = va.TexCoords + (vb.TexCoords - va.TexCoords) * f;
						m.Tangent = va.Tangent + (vb.Tangent - va.Tangent) * f;
						m.Bitangent = va.Bitangent + (vb.Bitangent - va.Bitangent) * f;
						V.push_back(m);
					}
				}
				for (int k = 1; k < n; k++) out.push_back(it->second + static_cast<uint32_t>(flip ? n - 1 - k : k - 1));
			}
			out.push_back(to);
		};
		std::vector<uint32_t> A, C, base;
		auto add = [&](uint32_t x, uint32_t y, uint32_t z) { I.push_back(x); I.push_back(y); I.push_back(z); };
		for (size_t t = 0; t < triangles; t++) {
			// The least cut edge is the base (a, c), the strip goes from the corner in front of it
			int cut[3], k = 0;
			for (int e = 0; e < 3; e++) cut[e] = pieces(si[t * 3 + e], si[t * 3 + (e + 1) % 3]);
			for (int e = 1; e < 3; e++) if (cut[e] < cut[k]) k = e;
			const uint32_t c = si[t * 3 + k], a_ = si[t * 3 + (k + 1) % 3], b_ = si[t * 3 + (k + 2) % 3];   // base c -> a, corner b
			if (cut[0] + cut[1] + cut[2] == 3) { add(a_, b_, c); continue; }
			chain(b_, a_, A);
			chain(b_, c, C);
			chain(a_, c, base);
			const size_t N = A.size() - 1, M = C.size() - 1;
			size_t i = 1, j = 1;
			auto last = [&](uint32_t x) { for (size_t q = 0; q + 1 < base.size(); q++) add(base[q], x, base[q + 1]); };   // the triangle with the base
			if (N == 1 && M == 1) { last(b_); continue; }
			add(A[1], b_, C[1]);
			while (i < N || j < M) {
				const bool left = j >= M || (i < N && static_cast<double>(i + 1) / N <= static_cast<double>(j + 1) / M);
				const uint32_t near_ = left ? A[i] : C[j];
				if (left) i++; else j++;
				if (i == N && j == M) last(near_);
				else add(A[i], near_, C[j]);
			}
		}
		return I.size() > si.size();
	}

}
