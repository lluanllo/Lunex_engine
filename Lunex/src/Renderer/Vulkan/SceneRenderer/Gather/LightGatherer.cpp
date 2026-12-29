#include "stpch.h"
#include "LightGatherer.h"
#include "GasGatherer.h"
#include "ParticleGatherer.h"

#include "Renderer/Sky/SkyState.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Lighting/LightSystem.h"
#include "Resources/Mesh/Model.h"

#include <algorithm>
#include <cmath>

namespace Lunex::VulkanScene {

	namespace {
		constexpr size_t kMaxPunctualLights = 1024;
		constexpr int kDirectional = 0, kPoint = 1, kSpot = 2, kBox = 3;

		// The mesh around a light (a bulb) does not block it: radius of the mesh's box around the light
		float BulbRadius(Entity entity, const glm::mat4& world) {
			float radius = 0.0f;
			if (!entity.HasComponent<MeshComponent>() || !entity.GetComponent<MeshComponent>().MeshModel) return radius;
			const glm::vec3 p = glm::vec3(world[3]);
			for (const auto& mesh : entity.GetComponent<MeshComponent>().MeshModel->GetMeshes()) {
				glm::vec3 mn, mx;
				Mesh::TransformAABB(world, mesh->GetAABBMin(), mesh->GetAABBMax(), mn, mx);
				if (glm::all(glm::greaterThanEqual(p, mn)) && glm::all(glm::lessThanEqual(p, mx)))
					radius = std::max(radius, glm::length(glm::max(p - mn, mx - p)) * 1.02f);
			}
			return radius;
		}

		// The sun of the scene as the Day Night Sky of the World says
		void ApplyDaySky(SceneFrameData& data, bool preview) {
			int sun = data.SunIndex;
			for (size_t i = 0; sun < 0 && i < data.Lights.size(); i++) if (static_cast<int>(data.Lights[i].DirType.w) == kDirectional) sun = static_cast<int>(i);
			if (sun < 0) return;
			GPULight& l = data.Lights[sun];
			glm::vec3 direction(l.DirType), color(l.Color);
			WorldDaySky::ApplyToSun(direction, color, l.Color.w, preview);
			l.DirType = glm::vec4(direction, l.DirType.w);
			l.Color = glm::vec4(color, l.Color.w);
		}

		void GatherLightComponents(Scene& scene, const VulkanRenderView& view, bool traced, SceneFrameData& data) {
			bool sunIsFlagged = false;
			auto lightView = scene.GetAllEntitiesWith<TransformComponent, LightComponent>();
			for (auto e : lightView) {
				Entity entity{ e, &scene };
				auto& lc = entity.GetComponent<LightComponent>();
				if (!lc.LightInstance || scene.IsHidden(e)) continue;
				const glm::mat4 world = scene.GetWorldTransform(entity);
				GPULight l;
				const int type = static_cast<int>(lc.GetType());
				l.PosRange = glm::vec4(glm::vec3(world[3]), lc.GetRange());
				l.DirType = glm::vec4(-glm::normalize(glm::vec3(world[2])), static_cast<float>(type));
				l.Color = glm::vec4(lc.GetColor(), lc.GetIntensity());
				l.Cone = glm::vec4(std::cos(glm::radians(lc.GetInnerConeAngle())), std::cos(glm::radians(lc.GetOuterConeAngle())), -1.0f, 0.0f);
				if (traced) {
					l.Cone.w = lc.GetCastShadows() ? 0.0f : 1.0f;
					if (type != kDirectional) l.Axis.w = BulbRadius(entity, world);
				}
				const int index = static_cast<int>(data.Lights.size());
				if ((type == kPoint || type == kSpot) && lc.GetCastShadows() && view.Shadows)
					data.LocalCandidates.push_back({ index, glm::length(glm::vec3(world[3]) - view.CameraPosition), lc.GetOuterConeAngle(), static_cast<int>(e) });
				// Shadowed sun: the light flagged as sun, else the first shadow-casting directional light
				if (type == kDirectional && lc.GetCastShadows() && (data.SunIndex < 0 || (lc.IsSunLight() && !sunIsFlagged))) {
					data.SunIndex = index;
					sunIsFlagged = lc.IsSunLight();
				}
				data.Lights.push_back(l);
				if (data.Lights.size() >= kMaxPunctualLights) break;
			}
			if (view.DrawSky) ApplyDaySky(data, view.ViewID >= kPreviewFirstView);
		}

		// Emissive meshes light the scene too (box lights). The ones that light the view most get shadow
		// maps: their light reaching the camera's surroundings (range squared goes with their power)
		void GatherEmissiveMeshes(Scene& scene, const VulkanRenderView& view, bool traced, const EmissiveLightSettings& settings, SceneFrameData& data) {
			const float emissiveLightIntensity = settings.Intensity;
			const int shadows = std::clamp(settings.Shadows, 0, 16);
			std::vector<LightEntry> emissive;
			LightSystem::CollectEmissive(&scene, emissive);
			struct Ranked { float Score; LocalShadowCandidate Candidate; };
			std::vector<Ranked> ranked;
			for (const LightEntry& entry : emissive) {
				const LightProperties& p = entry.Properties;
				const int entity = static_cast<int>(entry.EntityHandle);
				if (traced) {
					float& radiance = data.RadianceOf[entity];
					if (entry.UniformEmission && emissiveLightIntensity > 0.0f) data.UniformEmissionOf[entity] = p.Color * p.Intensity / emissiveLightIntensity;
					radiance = std::max(radiance, glm::dot(p.Color, glm::vec3(0.2126f, 0.7152f, 0.0722f)) * p.Intensity);
				}
				GPULight l;
				l.PosRange = glm::vec4(entry.WorldPosition, p.Range);
				l.DirType = glm::vec4(p.BoxAxisX, static_cast<float>(kBox));
				l.Color = glm::vec4(p.Color, p.Intensity);
				l.Cone = glm::vec4(p.BoxHalfZ, 0.0f, -1.0f, 0.0f);
				l.Axis = glm::vec4(p.BoxAxisY, 0.0f);
				if (view.Shadows && shadows > 0) {
					const float distance = glm::length(entry.WorldPosition - view.CameraPosition);
					ranked.push_back({ p.Range * p.Range / std::max(distance * distance, 1.0f), { static_cast<int>(data.Lights.size()), distance, 0.0f, entity } });
				}
				data.Lights.push_back(l);
			}
			const size_t keep = std::min(ranked.size(), static_cast<size_t>(shadows));
			std::partial_sort(ranked.begin(), ranked.begin() + keep, ranked.end(), [](const Ranked& a, const Ranked& b) { return a.Score > b.Score; });
			for (size_t i = 0; i < keep; i++) data.LocalCandidates.push_back(ranked[i].Candidate);
		}
	}

	void GatherLights(Scene& scene, const VulkanRenderView& view, bool traced, const EmissiveLightSettings& emissive, const GasSimulation& gas, const GpuParticles& particles, SceneFrameData& data) {
		GatherLightComponents(scene, view, traced, data);
		GatherGasLights(scene, view, gas, data);
		// (path traced: lights that move in every frame would start its image over each time)
		if (!traced) GatherParticleLights(scene, view, particles, data);
		data.PunctualCount = static_cast<uint32_t>(data.Lights.size());
		GatherEmissiveMeshes(scene, view, traced, emissive, data);
	}

	std::vector<LightReach> LightReaches(const std::vector<GPULight>& lights) {
		std::vector<LightReach> reach;
		reach.reserve(lights.size());
		for (const GPULight& l : lights)
			reach.push_back(static_cast<int>(l.DirType.w) == kDirectional ? LightReach::All()
				: LightReach::Sphere(glm::vec3(l.PosRange), std::max(l.PosRange.w, 1e-3f)));
		return reach;
	}

}
