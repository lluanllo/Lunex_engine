#include "stpch.h"
#include "TraceStages.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

#include <algorithm>
#include <cmath>

namespace Lunex::PathTrace::Stages {

	uint32_t CausticPhotonBudget(const PathTracerConfig& cfg) {
		return static_cast<uint32_t>(std::clamp(cfg.CausticPhotons, 1000, 2000000));
	}

	CausticPlan PlanCaustics(FrameContext& fc, const SceneInstances& scene, const FramePlan& p, GPUFrame& f) {
		const PathTraceInput& in = fc.In;
		const PathTracerConfig& cfg = fc.Cfg;
		const TraceView& v = fc.View;
		CausticPlan plan;
		if (!scene.Casters.empty() && !p.Debug) {
			std::vector<GPUCausticPair>& pairs = plan.Pairs;
			const std::vector<GPUEmissive>& emissive = scene.Emissive.Lights;
			const std::vector<float>& emissivePower = scene.Emissive.Power;
			const LightRecord* lightRecords = fc.LightRecords();
			const bool env = in.Environment != nullptr;
			const float limit = std::max(cfg.CausticLimit, 0.01f) / std::clamp(PostProcessRenderer::GetConfig().Exposure, 1e-6f, 1e6f);
			std::vector<float> weights;
			float finest = 1e9f, spread = 0.0f, best = 0.0f;
			const float skyExcess = env && in.EnvIntensity > 0.0f && f.EnvDist.z > 0.0f ? fc.State.Environment.Excess(limit / in.EnvIntensity) * in.EnvIntensity : 0.0f;
			float emitters = 0.0f;
			if (in.EmissiveLighting)
				for (size_t i = 0; i < emissivePower.size(); i++) {
					const float radiance = emissive[i].Radiance * in.EmissiveIntensity;
					if (radiance > limit) emitters += emissivePower[i] * in.EmissiveIntensity * (1.0f - limit / radiance);
				}
			const bool each = scene.Casters.size() * emissivePower.size() <= 8192;
			for (const CausticCaster& k : scene.Casters) {
				const float R = std::max(k.Radius, 1e-3f), away = std::max(glm::length(k.Center - in.CameraPosition) - R, 0.5f * R);
				// (in another room: the light it throws is hardly ever seen)
				const float importance = std::min(R / away, 1.0f) * std::max(std::sqrt(k.Seen), 0.08f);
				auto add = [&](int light, float power, int emitter = -1) {
					if (power <= 1e-7f) return;
					GPUCausticPair pair{};
					pair.Sphere = glm::vec4(k.Center, R);
					pair.Ids = glm::ivec4(light, k.Instance, emitter + 1, 0);
					pairs.push_back(pair);
					// (the square root: dim ones too are seen)
					weights.push_back(std::sqrt(power / (R * R)) * importance);
					if (weights.back() > best) { best = weights.back(); finest = away; spread = R; }
				};
				for (uint32_t i = 0; lightRecords && i < in.PunctualCount; i++) {
					const LightRecord& l = lightRecords[i];
					if (l.Cone.w > 0.5f) continue;   // casts no shadows
					const float lum = glm::dot(glm::vec3(l.Color), glm::vec3(0.2126f, 0.7152f, 0.0722f)) * l.Color.w;
					if (static_cast<int>(l.DirType.w) == 0) { add(static_cast<int>(i), lum * 3.14159f * R * R); continue; }
					const glm::vec3 to = k.Center - glm::vec3(l.PosRange);
					const float dist = glm::length(to), range = std::max(l.PosRange.w, 1e-3f);
					if (dist - R > range) continue;
					if (static_cast<int>(l.DirType.w) == 2) {
						const float angle = std::acos(std::clamp(glm::dot(to / std::max(dist, 1e-4f), glm::normalize(glm::vec3(l.DirType))), -1.0f, 1.0f));
						if (dist > R && angle > std::acos(std::clamp(l.Cone.y, -1.0f, 1.0f)) + std::asin(R / dist)) continue;
					}
					const float solid = dist > R ? 2.0f * 3.14159f * (1.0f - std::sqrt(1.0f - R * R / (dist * dist))) : 4.0f * 3.14159f;
					add(static_cast<int>(i), lum * solid / std::max(range * range * 0.01f, 1.0f));
				}
				add(-1, skyExcess * 3.14159f * R * R);
				// Emissive meshes one by one, the near ones get most of the photons
				if (emitters > 0.0f && !each) add(-2, emitters * 0.25f);
				for (size_t i = 0; each && i < emissivePower.size(); i++) {
					const float radiance = emissive[i].Radiance * in.EmissiveIntensity;
					if (radiance <= limit) continue;
					const glm::vec3 to = scene.Emissive.Boxes[i].first - k.Center;
					const float d2 = std::max(glm::dot(to, to), R * R);
					add(-2, emissivePower[i] * in.EmissiveIntensity * (1.0f - limit / radiance) * std::min(R * R / (4.0f * d2), 0.25f) * 4.0f, static_cast<int>(i));
				}
			}
			float sum = 0.0f;
			for (float w : weights) sum += w;
			if (sum > 0.0f) {
				plan.Photons = CausticPhotonBudget(cfg);
				float acc = 0.0f;
				for (size_t i = 0; i < pairs.size(); i++) {
					acc += weights[i];
					pairs[i].Pick = glm::vec4(i + 1 == pairs.size() ? 1.0f : acc / sum, weights[i] / sum, 0.0f, 0.0f);
				}
				// Fine enough for the screen, wide enough to hold some photons; shrinks while the image accumulates
				float radius = std::max(finest * std::max(f.PixelCone.y, 1e-5f) * cfg.CausticRadius, spread * std::sqrt(12.0f * sum / (best * static_cast<float>(plan.Photons))));
				radius = std::clamp(radius, 0.0005f, std::max(0.15f * spread, 0.001f));
				if (p.Accumulate) radius *= std::pow(static_cast<float>(v.Accumulated / p.Spp) + 1.0f, -1.0f / 6.0f);
				f.Caustic = glm::vec4(radius, 0.5f / radius, static_cast<float>(plan.Photons), limit);
				f.Caustic2.x = static_cast<float>(pairs.size());
			}
		}
		if (f.Caustic.w <= 0.0f) f.Caustic.w = 1e30f;
		return plan;
	}

}
