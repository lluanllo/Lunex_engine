#include "stpch.h"
#include "MeshLods.h"

#include "meshoptimizer.h"

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr float kNormalWeight = 0.5f, kUVWeight = 0.5f, kSkinWeight = 0.25f;

		// A point per bone: blended by the weights, it changes where the skinning does
		glm::vec3 BonePoint(int bone) {
			const uint32_t h = static_cast<uint32_t>(bone + 1) * 2654435761u;
			return glm::vec3(static_cast<float>((h >> 2) & 1023u), static_cast<float>((h >> 12) & 1023u), static_cast<float>(h >> 22)) / 1023.0f;
		}
	}

	MeshLods BuildMeshLods(const LodSource& source) {
		MeshLods lods;
		const size_t vertices = source.Positions.size(), indices = source.Indices.size() / 3 * 3;
		if (indices / 3 < kMinLodTriangles || vertices == 0) return lods;
		for (uint32_t i : source.Indices)
			if (i >= vertices) return lods;

		// What must not change much besides the shape: normals, UVs and, when skinned, the weights
		const bool normals = source.Normals.size() == vertices, uvs = source.UVs.size() == vertices;
		const bool skinned = source.BoneIDs.size() == vertices && source.BoneWeights.size() == vertices;
		const bool second = skinned && source.BoneIDs2.size() == vertices && source.BoneWeights2.size() == vertices;
		constexpr size_t kAttributes = 8;
		std::vector<float> attributes(vertices * kAttributes, 0.0f);
		glm::vec2 uvMin(0.0f), uvMax(0.0f);
		if (uvs) uvMin = uvMax = source.UVs[0];
		for (size_t v = 0; v < vertices; v++) {
			float* a = &attributes[v * kAttributes];
			if (normals) { a[0] = source.Normals[v].x; a[1] = source.Normals[v].y; a[2] = source.Normals[v].z; }
			if (uvs) {
				a[3] = source.UVs[v].x; a[4] = source.UVs[v].y;
				uvMin = glm::min(uvMin, source.UVs[v]); uvMax = glm::max(uvMax, source.UVs[v]);
			}
			if (skinned) {
				glm::vec3 p(0.0f);
				for (int i = 0; i < 4; i++) {
					p += BonePoint(source.BoneIDs[v][i]) * source.BoneWeights[v][i];
					if (second) p += BonePoint(source.BoneIDs2[v][i]) * source.BoneWeights2[v][i];
				}
				a[5] = p.x; a[6] = p.y; a[7] = p.z;
			}
		}
		// (tiled UVs run far past 1: weighed by how far they do)
		const float uv = kUVWeight / std::max({ uvMax.x - uvMin.x, uvMax.y - uvMin.y, 1.0f });
		const float weights[kAttributes] = { kNormalWeight, kNormalWeight, kNormalWeight, uv, uv, kSkinWeight, kSkinWeight, kSkinWeight };

		const float* positions = &source.Positions[0].x;
		const float scale = meshopt_simplifyScale(positions, vertices, sizeof(glm::vec3));
		std::vector<uint32_t> simplified(indices);
		size_t previous = indices;
		float error = 0.0f;
		for (int level = 0; level < kMaxMeshLods; level++) {
			// From the original each time: errors do not pile up. Open borders are locked: submeshes meet
			// there, and each one is simplified without knowing the others
			float relative = 0.0f;
			const size_t count = meshopt_simplifyWithAttributes(simplified.data(), source.Indices.data(), indices, positions, vertices, sizeof(glm::vec3),
				attributes.data(), kAttributes * sizeof(float), weights, kAttributes, nullptr, (indices / 3 >> (level + 1)) * 3, 1.0f, meshopt_SimplifyLockBorder, &relative);
			if (count == 0 || count * 4 > previous * 3) break;   // removes too little to be worth it
			error = std::max(error, relative * scale);
			lods.Levels.push_back({ static_cast<uint32_t>(lods.Indices.size()), static_cast<uint32_t>(count), error });
			lods.Indices.insert(lods.Indices.end(), simplified.begin(), simplified.begin() + count);
			previous = count;
		}
		return lods;
	}

	int ChooseLod(const MeshLods::Level* levels, int count, float scale, float distance, float pixelsPerUnit, float maxPixels) {
		if (!(maxPixels > 0.0f) || !(distance > 0.0f)) return -1;
		for (int i = count - 1; i >= 0; i--)
			if (levels[i].Error * scale * pixelsPerUnit <= maxPixels * distance) return i;
		return -1;
	}

}
