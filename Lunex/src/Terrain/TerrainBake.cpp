#include "stpch.h"
#include "TerrainBake.h"

#include "Heightfield.h"
#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex::Terrain {

	bool BakeModel(Heightfield& heights, const Model& model) {
		const int res = static_cast<int>(heights.GetResolution());
		std::vector<float> top(static_cast<size_t>(res) * res, -std::numeric_limits<float>::infinity());

		for (const Ref<Mesh>& mesh : model.GetMeshes()) {
			if (!mesh) continue;
			const auto& vertices = mesh->GetVertices();
			const auto& indices = mesh->GetIndices();
			for (size_t i = 0; i + 2 < indices.size(); i += 3) {
				// The triangle in sample coordinates (x, z) with its heights
				glm::vec2 p[3];
				float h[3];
				for (int k = 0; k < 3; k++) {
					const glm::vec3& v = vertices[indices[i + k]].Position;
					p[k] = heights.LocalToSample({ v.x, v.z });
					h[k] = v.y;
				}
				const float area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
				if (std::abs(area) < 1e-12f) continue;   // seen edge-on from above
				const glm::ivec2 lo = glm::max(glm::ivec2(glm::ceil(glm::min(glm::min(p[0], p[1]), p[2]))), glm::ivec2(0));
				const glm::ivec2 hi = glm::min(glm::ivec2(glm::floor(glm::max(glm::max(p[0], p[1]), p[2]))), glm::ivec2(res - 1));
				for (int z = lo.y; z <= hi.y; z++)
					for (int x = lo.x; x <= hi.x; x++) {
						const glm::vec2 s(static_cast<float>(x), static_cast<float>(z));
						const float w0 = ((p[1].x - s.x) * (p[2].y - s.y) - (p[2].x - s.x) * (p[1].y - s.y)) / area;
						const float w1 = ((p[2].x - s.x) * (p[0].y - s.y) - (p[0].x - s.x) * (p[2].y - s.y)) / area;
						const float w2 = 1.0f - w0 - w1;
						constexpr float kEdge = -1e-4f;   // samples on shared edges belong to both triangles
						if (w0 < kEdge || w1 < kEdge || w2 < kEdge) continue;
						float& best = top[static_cast<size_t>(z) * res + x];
						best = std::max(best, w0 * h[0] + w1 * h[1] + w2 * h[2]);
					}
			}
		}

		bool covered = false;
		std::vector<float> result = heights.GetHeights();
		for (size_t i = 0; i < result.size(); i++)
			if (std::isfinite(top[i])) { result[i] = top[i]; covered = true; }
		if (covered) heights.Assign(heights.GetResolution(), heights.GetSize(), std::move(result));
		return covered;
	}

}
