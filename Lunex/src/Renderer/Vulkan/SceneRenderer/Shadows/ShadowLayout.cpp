#include "stpch.h"
#include "ShadowLayout.h"

#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Scene/Camera/CameraData.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::VulkanScene {

	namespace {
		constexpr float kShadowDistance = 100.0f;   // view depth the sun's shadow reaches
		constexpr float kBackDistance = 200.0f;      // casters between the sun and a box
		constexpr float kSplitLog = 0.75f;           // cascade ends: mostly logarithmic, partly even

		// Box of the light around `corners`, snapped to whole texels of a tile
		void FitBox(SunShadowFit& fit, int i, const glm::vec3* corners, int count, const glm::vec3& dir) {
			glm::vec3 center(0.0f);
			for (int c = 0; c < count; c++) center += corners[c];
			center /= static_cast<float>(count);
			float radius = 0.0f;
			for (int c = 0; c < count; c++) radius = std::max(radius, glm::length(corners[c] - center));
			// Quantized: the texel size stays the same while the camera moves
			radius = std::max(std::ceil(radius * 16.0f) / 16.0f, 0.25f);
			const glm::vec3 up = std::abs(dir.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
			const glm::mat4 lightView = glm::lookAt(center - dir * (radius + kBackDistance), center, up);
			const float depth = 2.0f * radius + kBackDistance;
			glm::mat4 lightProj = glm::ortho(-radius, radius, -radius, radius, 0.0f, depth);
			// Snap to whole texels: no shimmering when the camera moves
			glm::vec4 origin = lightProj * lightView * glm::vec4(0, 0, 0, 1);
			origin *= static_cast<float>(kSunCascadeSize) * 0.5f;
			const glm::vec4 offset = (glm::round(origin) - origin) * (2.0f / static_cast<float>(kSunCascadeSize));
			lightProj[3][0] += offset.x;
			lightProj[3][1] += offset.y;
			fit.ViewProj[i] = lightProj * lightView;
			fit.View[i] = lightView;
			fit.Radius[i] = radius;
			fit.Texel[i] = 2.0f * radius / static_cast<float>(kSunCascadeSize);
			fit.Depth[i] = depth;
		}

		// Whether the pyramid of a light's tile (apex at the light, base at its range) reaches into `view`
		bool TileTouches(const ViewFrustum& view, const glm::mat4& tileViewProj, const glm::vec3& apex) {
			const glm::mat4 inv = glm::inverse(tileViewProj);
			glm::vec3 points[5] = { apex };
			int n = 1;
			for (int y = -1; y <= 1; y += 2)
				for (int x = -1; x <= 1; x += 2) {
					const glm::vec4 p = inv * glm::vec4(static_cast<float>(x), static_cast<float>(y), 1.0f, 1.0f);
					points[n++] = glm::vec3(p) / p.w;
				}
			for (const FrustumPlane& plane : view.Planes) {
				bool outside = true;
				for (const glm::vec3& p : points) outside &= plane.DistanceToPoint(p) < 0.0f;
				if (outside) return false;
			}
			return true;
		}
	}

	bool SunShadowFit::Touches(int i, const glm::vec3& center, float radius) const {
		const glm::vec3 c = glm::vec3(View[i] * glm::vec4(center, 1.0f));
		// Anything along the light's axis can block it (the box reaches back towards the sun)
		return std::abs(c.x) - radius <= Radius[i] && std::abs(c.y) - radius <= Radius[i] && -c.z - radius <= 2.0f * Radius[i] + kBackDistance;
	}

	SunShadowFit FitSunShadow(const VulkanRenderView& view, const glm::mat4& viewProj, const glm::vec3& dir) {
		SunShadowFit fit;
		const glm::mat4 invVP = glm::inverse(viewProj);
		const glm::mat4& P = view.Projection;
		const bool ortho = std::abs(P[3][3] - 1.0f) < 1e-4f;
		// Rays of the four screen corners, from the near plane to the far one
		glm::vec3 nearP[4], farP[4];
		int c = 0;
		for (int y = -1; y <= 1; y += 2)
			for (int x = -1; x <= 1; x += 2, c++) {
				const glm::vec4 n = invVP * glm::vec4(x, y, -1.0f, 1.0f);
				const glm::vec4 f = invVP * glm::vec4(x, y, 1.0f, 1.0f);
				nearP[c] = glm::vec3(n) / n.w;
				farP[c] = glm::vec3(f) / f.w;
			}
		glm::vec3 corners[8];
		if (ortho) {
			// One box: a slab around the focal depth, as deep as the visible area is wide
			const float range = std::min(std::max(1.0f / std::max(std::abs(P[0][0]), 1e-6f), 1.0f / std::max(std::abs(P[1][1]), 1e-6f)) * 1.5f, 200.0f);
			const float focus = view.FocusDistance > 0.0f ? view.FocusDistance : range;
			for (int k = 0; k < 4; k++) {
				const float len = std::max(glm::length(farP[k] - nearP[k]), 1e-4f);
				corners[2 * k] = nearP[k] + (farP[k] - nearP[k]) * std::clamp((focus - range) / len, 0.0f, 1.0f);
				corners[2 * k + 1] = nearP[k] + (farP[k] - nearP[k]) * std::clamp((focus + range) / len, 0.0f, 1.0f);
			}
			FitBox(fit, 0, corners, 8, dir);
			fit.Count = 1;
			fit.Far = glm::vec4(1e30f);
			return fit;
		}
		// Perspective: the view depth grows linearly along each corner ray between the planes
		const float zNear = P[3][2] / (P[2][2] - 1.0f), zFar = P[3][2] / (P[2][2] + 1.0f);
		const float end = std::min(kShadowDistance, zFar);
		float start = zNear;
		for (int i = 0; i < kSunCascades; i++) {
			const float t = static_cast<float>(i + 1) / static_cast<float>(kSunCascades);
			const float logSplit = zNear * std::pow(end / zNear, t), evenSplit = zNear + (end - zNear) * t;
			const float stop = i + 1 == kSunCascades ? end : glm::mix(evenSplit, logSplit, kSplitLog);
			for (int k = 0; k < 4; k++) {
				corners[2 * k] = glm::mix(nearP[k], farP[k], (start - zNear) / (zFar - zNear));
				corners[2 * k + 1] = glm::mix(nearP[k], farP[k], (stop - zNear) / (zFar - zNear));
			}
			FitBox(fit, i, corners, 8, dir);
			fit.Far[i] = stop;
			// Neighbours overlap a little: the shaders blend across the border
			start = stop - (stop - start) * 0.1f;
		}
		fit.Count = kSunCascades;
		return fit;
	}

	LocalShadowLayout LayoutLocalShadows(std::vector<GPULight>& lights, std::vector<LocalShadowCandidate>& candidates, const ViewFrustum& view) {
		constexpr int kSpot = 2;
		LocalShadowLayout layout;
		// A light whose reach is out of view lights nothing that is seen
		candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&](const LocalShadowCandidate& c) {
			const GPULight& l = lights[c.Light];
			return !view.IntersectsSphere(glm::vec3(l.PosRange), std::max(l.PosRange.w, 0.1f));
		}), candidates.end());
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
		auto addTile = [&](const glm::mat4& vp, const glm::vec3& pos, float range, int owner, float fov) {
			const uint32_t t = static_cast<uint32_t>(layout.Tiles.size());
			layout.Tiles.push_back({ vp, glm::vec4((t % perRow) * tileUV, (t / perRow) * tileUV, tileUV, tileUV) });
			layout.Owners.push_back({ pos, range, owner, TileTouches(view, vp, pos), 2.0f * std::tan(fov * 0.5f) / static_cast<float>(layout.TileSize) });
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
				addTile(glm::perspective(fov, 1.0f, 0.05f, range) * glm::lookAt(pos, pos + dir, up), pos, range, c.Entity, fov);
			}
			else {
				static const glm::vec3 targets[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
				static const glm::vec3 ups[6] = { { 0, -1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { 0, -1, 0 }, { 0, -1, 0 } };
				const glm::mat4 proj = glm::perspective(faceFov, 1.0f, 0.05f, range);
				for (int f = 0; f < 6; f++) addTile(proj * glm::lookAt(pos, pos + targets[f], ups[f]), pos, range, c.Entity, faceFov);
			}
		}
		return layout;
	}

}
