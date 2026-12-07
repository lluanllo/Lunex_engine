#include "stpch.h"
#include "LightClusters.h"

#include <algorithm>
#include <cmath>

namespace Lunex::VulkanScene {

	namespace {
		constexpr int kDirectional = 0;
		constexpr float kMaxFar = 2000.0f;   // farther than this, the last slice

		// Clusters a light covers: [lo, hi] on each axis (cols, rows, slices)
		struct Box { glm::ivec3 Lo, Hi; };
	}

	LightClusters BuildLightClusters(const std::vector<GPULight>& lights, const glm::mat4& view, const glm::mat4& P) {
		LightClusters out;
		const bool ortho = std::abs(P[3][3] - 1.0f) < 1e-4f;
		// Depth range of the view (OpenGL clip convention, as the projections are built)
		float zNear = 0.1f, zFar = kMaxFar;
		if (!ortho) {
			zNear = std::max(P[3][2] / (P[2][2] - 1.0f), 1e-3f);
			const float f = P[3][2] / (P[2][2] + 1.0f);
			zFar = f > zNear ? std::min(f, kMaxFar) : kMaxFar;
			zFar = std::max(zFar, zNear * 2.0f);
		}
		const int cols = kClusterCols, rows = kClusterRows, slices = ortho ? 1 : kClusterSlices;
		const float sliceScale = ortho ? 0.0f : static_cast<float>(slices) / std::log(zFar / zNear);
		auto sliceOf = [&](float z) {
			if (ortho) return 0;
			return std::clamp(static_cast<int>(std::floor(std::log(std::max(z, zNear) / zNear) * sliceScale)), 0, slices - 1);
		};
		const glm::ivec3 all[2] = { glm::ivec3(0), glm::ivec3(cols - 1, rows - 1, slices - 1) };

		std::vector<Box> boxes(lights.size());
		std::vector<bool> used(lights.size(), false);
		for (size_t i = 0; i < lights.size(); i++) {
			const GPULight& l = lights[i];
			if (static_cast<int>(l.DirType.w) == kDirectional) { boxes[i] = { all[0], all[1] }; used[i] = true; continue; }
			const float r = std::max(l.PosRange.w, 1e-3f);
			const glm::vec3 c = glm::vec3(view * glm::vec4(glm::vec3(l.PosRange), 1.0f));
			const float depth = -c.z;
			if (!ortho && depth + r < zNear) continue;   // behind the camera
			Box b{ all[0], all[1] };
			b.Lo.z = sliceOf(depth - r);
			b.Hi.z = sliceOf(depth + r);
			// Screen rectangle of its bounding box (all of it in front of the camera; else the whole screen)
			if (ortho || depth - r > zNear) {
				glm::vec2 lo(1e30f), hi(-1e30f);
				for (int k = 0; k < 8; k++) {
					const glm::vec3 corner = c + glm::vec3(k & 1 ? r : -r, k & 2 ? r : -r, k & 4 ? r : -r);
					const glm::vec4 clip = P * glm::vec4(corner, 1.0f);
					const glm::vec2 ndc = glm::vec2(clip) / clip.w;
					lo = glm::min(lo, ndc);
					hi = glm::max(hi, ndc);
				}
				if (hi.x < -1.0f || hi.y < -1.0f || lo.x > 1.0f || lo.y > 1.0f) continue;   // off screen
				auto tile = [](float ndc, int count) { return std::clamp(static_cast<int>(std::floor((ndc * 0.5f + 0.5f) * count)), 0, count - 1); };
				b.Lo.x = tile(lo.x, cols); b.Hi.x = tile(hi.x, cols);
				b.Lo.y = tile(lo.y, rows); b.Hi.y = tile(hi.y, rows);
			}
			boxes[i] = b;
			used[i] = true;
		}

		// Count, then place: Data = [first, count] per cluster, then the indices
		const size_t clusters = static_cast<size_t>(cols) * rows * slices;
		auto indexOf = [&](int x, int y, int z) { return (static_cast<size_t>(z) * rows + y) * cols + x; };
		std::vector<uint32_t> counts(clusters, 0);
		for (size_t i = 0; i < lights.size(); i++) {
			if (!used[i]) continue;
			const Box& b = boxes[i];
			for (int z = b.Lo.z; z <= b.Hi.z; z++)
				for (int y = b.Lo.y; y <= b.Hi.y; y++)
					for (int x = b.Lo.x; x <= b.Hi.x; x++) counts[indexOf(x, y, z)]++;
		}
		out.Data.resize(clusters * 2);
		uint32_t next = static_cast<uint32_t>(clusters * 2);
		for (size_t k = 0; k < clusters; k++) {
			out.Data[2 * k] = next;
			out.Data[2 * k + 1] = 0;
			next += counts[k];
		}
		out.Data.resize(next);
		for (size_t i = 0; i < lights.size(); i++) {
			if (!used[i]) continue;
			const Box& b = boxes[i];
			for (int z = b.Lo.z; z <= b.Hi.z; z++)
				for (int y = b.Lo.y; y <= b.Hi.y; y++)
					for (int x = b.Lo.x; x <= b.Hi.x; x++) {
						const size_t k = indexOf(x, y, z);
						out.Data[out.Data[2 * k] + out.Data[2 * k + 1]++] = static_cast<uint32_t>(i);
					}
		}
		out.Grid = glm::vec4(static_cast<float>(cols), static_cast<float>(rows), static_cast<float>(slices), 1.0f);
		out.Depth = glm::vec4(zNear, sliceScale, 0.0f, 0.0f);
		return out;
	}

}
