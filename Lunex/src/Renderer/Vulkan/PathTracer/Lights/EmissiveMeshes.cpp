#include "stpch.h"
#include "EmissiveMeshes.h"

#include "Resources/Mesh/Mesh.h"

#include <cstring>
#include <vector>

namespace Lunex::PathTrace {

	const EmissiveMesh& EmissiveMeshes::Get(uint64_t meshKey, const Mesh& mesh, uint64_t tick) {
		EmissiveMesh& e = m_Meshes[meshKey];
		e.LastUsed = tick;
		if (e.Cdf.Handle) return e;
		const auto& verts = mesh.GetVertices();
		const auto& idx = mesh.GetIndices();
		std::vector<float> cdf(idx.size() / 3);
		double sum = 0.0;
		for (size_t t = 0; t < cdf.size(); t++) {
			const glm::vec3& a = verts[idx[t * 3]].Position;
			sum += 0.5 * glm::length(glm::cross(verts[idx[t * 3 + 1]].Position - a, verts[idx[t * 3 + 2]].Position - a));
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
		e.Area = static_cast<float>(sum);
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
