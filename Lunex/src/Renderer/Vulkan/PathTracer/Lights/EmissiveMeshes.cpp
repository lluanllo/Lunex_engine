#include "stpch.h"
#include "EmissiveMeshes.h"

#include "Assets/Materials/MaterialEmission.h"
#include "Resources/Mesh/Mesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace Lunex::PathTrace {

	namespace {
		float Luma(const glm::vec3& c) { return glm::dot(c, glm::vec3(0.2126f, 0.7152f, 0.0722f)); }

		// Light of a triangle per unit area, from the bake: sub-triangles about one texel each (a few
		// samples at most on very big meshes). A little of the brightest sample is kept, so thin lines
		// that fall between the samples are not lost
		float TriangleEmission(const EmissionMap& map, const glm::vec2& a, const glm::vec2& b, const glm::vec2& c, int maxSteps) {
			const float texels = 0.5f * std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) * EmissionMap::kSize * EmissionMap::kSize;
			const int steps = std::clamp(static_cast<int>(std::ceil(std::sqrt(texels * 2.0f))), 1, maxSteps);
			float sum = 0.0f, peak = 0.0f;
			for (int i = 0; i < steps; i++)
				for (int j = 0; j < 2 * i + 1; j++) {
					const bool flipped = (j & 1) != 0;
					const float row = (static_cast<float>(i) + (flipped ? 1.0f / 3.0f : 2.0f / 3.0f)) / steps;
					const float col = (static_cast<float>(j / 2) + (flipped ? 2.0f / 3.0f : 1.0f / 3.0f)) / steps;
					const float wc = std::min(col, row), wb = row - wc, wa = 1.0f - row;
					const float e = Luma(map.Sample(a * wa + b * wb + c * wc));
					sum += e;
					peak = std::max(peak, e);
				}
			return 0.7f * sum / static_cast<float>(steps * steps) + 0.3f * peak;
		}
	}

	std::vector<double> EmissiveMeshes::TriangleWeights(const Mesh& mesh, const EmissionMap* map) {
		const auto& verts = mesh.GetVertices();
		const auto& idx = mesh.GetIndices();
		const size_t count = idx.size() / 3;
		std::vector<double> area(count), weight(count);
		double areaSum = 0.0, lightSum = 0.0;
		const int maxSteps = count > 200000 ? 1 : count > 20000 ? 3 : 8;
		for (size_t t = 0; t < count; t++) {
			const Vertex& a = verts[idx[t * 3]];
			const Vertex& b = verts[idx[t * 3 + 1]];
			const Vertex& c = verts[idx[t * 3 + 2]];
			area[t] = 0.5 * glm::length(glm::cross(b.Position - a.Position, c.Position - a.Position));
			areaSum += area[t];
			if (map) {
				weight[t] = area[t] * TriangleEmission(*map, a.TexCoords, b.TexCoords, c.TexCoords, maxSteps);
				lightSum += weight[t];
			}
		}
		if (!map || lightSum <= 0.0 || areaSum <= 0.0) return area;
		// Every triangle keeps a little: what the bake misses (finer than its texels, changed since) can still be chosen
		const double floor = 0.02 * lightSum / areaSum;
		for (size_t t = 0; t < count; t++) weight[t] += area[t] * floor;
		return weight;
	}

	const EmissiveMesh& EmissiveMeshes::Get(uint64_t meshKey, const Mesh& mesh, const EmissionMap* map, uint64_t tick) {
		if (map && map->Black) map = nullptr;
		// One CDF by area and one by light per mesh. A new bake replaces the old one now and then: animated
		// materials are baked again and again, and any CDF gives the right light (only the noise changes), so
		// big meshes wait longer. The instances of this frame keep their address
		EmissiveMesh& e = m_Meshes[map ? meshKey ^ 0x9E3779B97F4A7C15ull : meshKey];
		e.LastUsed = tick;
		const uint64_t mapID = map ? map->ID : 0;
		const uint64_t wait = std::max<uint64_t>(20, mesh.GetIndices().size() / 6000);
		if (e.Cdf.Handle && (e.MapID == mapID || tick - e.BuiltAt < wait)) return e;

		const std::vector<double> weight = TriangleWeights(mesh, map);
		std::vector<float> cdf(weight.size());
		double sum = 0.0;
		for (size_t t = 0; t < cdf.size(); t++) {
			sum += weight[t];
			cdf[t] = static_cast<float>(sum);
		}
		if (sum > 0.0) for (float& c : cdf) c = static_cast<float>(c / sum);
		if (!cdf.empty()) cdf.back() = 1.0f;
		// Where the search of every part starts
		const size_t triangleCount = cdf.size();
		cdf.resize(triangleCount * 2);
		for (size_t k = 0, at = 0; k < triangleCount; k++) {
			while (at + 1 < triangleCount && cdf[at] < static_cast<float>(k) / static_cast<float>(triangleCount)) at++;
			const int start = static_cast<int>(at);
			std::memcpy(&cdf[triangleCount + k], &start, 4);
		}
		double area = 0.0;
		if (map) {
			const auto& verts = mesh.GetVertices();
			const auto& idx = mesh.GetIndices();
			for (size_t t = 0; t + 2 < idx.size(); t += 3)
				area += 0.5 * glm::length(glm::cross(verts[idx[t + 1]].Position - verts[idx[t]].Position, verts[idx[t + 2]].Position - verts[idx[t]].Position));
		}
		else area = sum;
		Drop(e.Cdf);
		e.Area = static_cast<float>(area);
		e.MapID = mapID;
		e.BuiltAt = tick;
		e.Cdf = Upload(cdf.data(), cdf.size() * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		return e;
	}

	void EmissiveMeshes::Purge(uint64_t tick) {
		for (auto it = m_Meshes.begin(); it != m_Meshes.end();) {
			if (tick - it->second.LastUsed > 600) { Drop(it->second.Cdf); it = m_Meshes.erase(it); }
			else ++it;
		}
	}

}
