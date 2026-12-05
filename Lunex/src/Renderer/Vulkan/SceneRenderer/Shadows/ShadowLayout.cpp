#include "stpch.h"
#include "ShadowLayout.h"

#include "Renderer/Vulkan/VulkanSceneRenderer.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::VulkanScene {

	SunShadowFit FitSunShadow(const VulkanRenderView& view, const glm::mat4& viewProj, const glm::vec3& dir) {
		constexpr float kShadowDistance = 60.0f;
		constexpr float kBackDistance = 200.0f;      // casters between the sun and the view box
		const glm::mat4 invVP = glm::inverse(viewProj);
		const bool ortho = std::abs(view.Projection[3][3] - 1.0f) < 1e-4f;
		// Orthographic: a slab around the focal depth, as deep as the visible area is wide
		const float orthoRange = ortho ? std::min(std::max(1.0f / std::max(std::abs(view.Projection[0][0]), 1e-6f),
			1.0f / std::max(std::abs(view.Projection[1][1]), 1e-6f)) * 1.5f, 200.0f) : 0.0f;
		glm::vec3 corners[8];
		int c = 0;
		for (int y = -1; y <= 1; y += 2)
			for (int x = -1; x <= 1; x += 2) {
				glm::vec4 n = invVP * glm::vec4(x, y, -1.0f, 1.0f);
				glm::vec4 f = invVP * glm::vec4(x, y, 1.0f, 1.0f);
				const glm::vec3 np = glm::vec3(n) / n.w, fp = glm::vec3(f) / f.w;
				const float len = std::max(glm::length(fp - np), 1e-4f);
				if (ortho) {
					// The near plane sits at the eye (ortho near = small): depth along the ray ~ distance
					const float focus = view.FocusDistance > 0.0f ? view.FocusDistance : orthoRange;
					corners[c++] = np + (fp - np) * std::clamp((focus - orthoRange) / len, 0.0f, 1.0f);
					corners[c++] = np + (fp - np) * std::clamp((focus + orthoRange) / len, 0.0f, 1.0f);
				}
				else {
					corners[c++] = np;
					corners[c++] = np + (fp - np) * std::min(1.0f, kShadowDistance / len);
				}
			}
		glm::vec3 center(0.0f);
		for (const auto& p : corners) center += p;
		center /= 8.0f;
		float radius = 0.0f;
		for (const auto& p : corners) radius = std::max(radius, glm::length(p - center));
		radius = std::ceil(radius * 2.0f) * 0.5f;   // quantized: stable texel size while the camera moves
		const glm::vec3 up = std::abs(dir.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
		const glm::mat4 lightView = glm::lookAt(center - dir * (radius + kBackDistance), center, up);
		glm::mat4 lightProj = glm::ortho(-radius, radius, -radius, radius, 0.0f, 2.0f * radius + kBackDistance);
		// Snap to whole texels: no shimmering when the camera moves
		glm::vec4 origin = lightProj * lightView * glm::vec4(0, 0, 0, 1);
		origin *= static_cast<float>(kShadowSize) * 0.5f;
		const glm::vec4 offset = (glm::round(origin) - origin) * (2.0f / static_cast<float>(kShadowSize));
		lightProj[3][0] += offset.x;
		lightProj[3][1] += offset.y;
		SunShadowFit fit;
		fit.LightViewProj = lightProj * lightView;
		fit.WorldTexel = 2.0f * radius / static_cast<float>(kShadowSize);
		return fit;
	}

	LocalShadowLayout LayoutLocalShadows(std::vector<GPULight>& lights, std::vector<LocalShadowCandidate>& candidates) {
		constexpr int kSpot = 2;
		LocalShadowLayout layout;
		std::sort(candidates.begin(), candidates.end(), [](const LocalShadowCandidate& a, const LocalShadowCandidate& b) { return a.Distance < b.Distance; });
		// Smaller tiles when many are wanted
		uint32_t wanted = 0;
		for (const LocalShadowCandidate& c : candidates) wanted += static_cast<int>(lights[c.Light].DirType.w) == kSpot ? 1u : 6u;
		while (layout.TileSize > 256 && wanted > (kLocalShadowSize / layout.TileSize) * (kLocalShadowSize / layout.TileSize)) layout.TileSize /= 2;
		const uint32_t perRow = kLocalShadowSize / layout.TileSize;
		const uint32_t maxTiles = perRow * perRow;
		const float tileUV = static_cast<float>(layout.TileSize) / static_cast<float>(kLocalShadowSize);
		// Cube faces overlap a few texels: filters never need a neighbour face
		const float faceFov = 2.0f * std::atan(1.0f + 40.0f / static_cast<float>(layout.TileSize));
		auto addTile = [&](const glm::mat4& vp, const glm::vec3& pos, float range, int owner) {
			const uint32_t t = static_cast<uint32_t>(layout.Tiles.size());
			layout.Tiles.push_back({ vp, glm::vec4((t % perRow) * tileUV, (t / perRow) * tileUV, tileUV, tileUV) });
			layout.Owners.push_back({ pos, range, owner });
		};
		for (const LocalShadowCandidate& c : candidates) {
			GPULight& l = lights[c.Light];
			const int type = static_cast<int>(l.DirType.w);
			const uint32_t need = type == kSpot ? 1u : 6u;
			if (layout.Tiles.size() + need > maxTiles) continue;
			const glm::vec3 pos = glm::vec3(l.PosRange);
			const float range = std::max(l.PosRange.w, 0.1f);
			l.Cone.z = static_cast<float>(layout.Tiles.size());
			if (type == kSpot) {
				const glm::vec3 dir = glm::normalize(glm::vec3(l.DirType));
				const glm::vec3 up = std::abs(dir.y) > 0.999f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
				const float fov = glm::clamp(glm::radians(c.OuterCone) * 2.0f + 0.05f, glm::radians(5.0f), glm::radians(170.0f));
				addTile(glm::perspective(fov, 1.0f, 0.05f, range) * glm::lookAt(pos, pos + dir, up), pos, range, c.Entity);
			}
			else {
				static const glm::vec3 targets[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
				static const glm::vec3 ups[6] = { { 0, -1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { 0, -1, 0 }, { 0, -1, 0 } };
				const glm::mat4 proj = glm::perspective(faceFov, 1.0f, 0.05f, range);
				for (int f = 0; f < 6; f++) addTile(proj * glm::lookAt(pos, pos + targets[f], ups[f]), pos, range, c.Entity);
			}
		}
		return layout;
	}

}
