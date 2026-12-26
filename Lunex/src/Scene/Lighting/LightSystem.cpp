#include "stpch.h"
#include "LightSystem.h"
#include "Renderer/Sky/SkyState.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Resources/Render/MaterialInstance.h"
#include "Resources/Mesh/Model.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Assets/Materials/MaterialEmission.h"

#include <algorithm>
#include <cmath>
#include "Log/Log.h"

namespace Lunex {

	LightSystem& LightSystem::Get() {
		static LightSystem instance;
		return instance;
	}

	void LightSystem::Initialize() {
		if (m_Initialized) return;
		
		m_Lights.clear();
		m_AmbientColor = glm::vec3(0.03f);
		m_AmbientIntensity = 1.0f;
		m_DirectionalCount = 0;
		m_PointCount = 0;
		m_SpotCount = 0;
		
		// Reset sun light state
		m_HasSunLight = false;
		m_SunLightDirection = glm::vec3(0.0f, -1.0f, 0.0f);
		m_SunLightColor = glm::vec3(1.0f);
		m_SunLightIntensity = 1.0f;
		m_SunLightIntensityMultiplier = 1.0f;
		
		m_Initialized = true;
		LNX_LOG_INFO("LightSystem initialized");
	}

	void LightSystem::Shutdown() {
		m_Lights.clear();
		m_Initialized = false;
		LNX_LOG_INFO("LightSystem shutdown");
	}

	void LightSystem::SyncFromScene(Scene* scene, bool emissive) {
		if (!scene) return;
		
		m_Lights.clear();
		
		// Reset sun light tracking
		m_HasSunLight = false;
		bool foundSunLight = false;
		
		auto view = scene->GetAllEntitiesWith<LightComponent, TransformComponent>();
		for (auto entityID : view) {
			Entity entity{ entityID, scene };
			
			auto& lightComp = entity.GetComponent<LightComponent>();
			auto& transform = entity.GetComponent<TransformComponent>();
			
			if (!lightComp.LightInstance || scene->IsHidden(entityID)) continue;
			
			LightEntry entry;
			entry.EntityID = entity.GetUUID();
			entry.EntityHandle = static_cast<uint32_t>(entityID);

			// World-space transform (lights parented to other entities must follow them)
			glm::mat4 world = scene->GetWorldTransform(entity);
			entry.WorldPosition = glm::vec3(world[3]);
			entry.WorldDirection = -glm::normalize(glm::vec3(world[2]));

			// Copy properties from Light component
			auto* light = lightComp.LightInstance.get();
			entry.Properties.Type = light->GetType();
			entry.Properties.Color = light->GetColor();
			entry.Properties.Intensity = light->GetIntensity();
			entry.Properties.Range = light->GetRange();
			entry.Properties.Attenuation = light->GetAttenuation();
			entry.Properties.InnerConeAngle = light->GetInnerConeAngle();
			entry.Properties.OuterConeAngle = light->GetOuterConeAngle();
			entry.Properties.CastShadows = light->GetCastShadows();
			
			// Copy Sun/Sky settings
			entry.Properties.SunSky = light->GetSunSkySettings();
			
			entry.IsActive = true;
			entry.IsVisible = true;
			
			if (!foundSunLight && entry.Properties.Type == LightType::Directional && entry.Properties.SunSky.IsSunLight)
				WorldDaySky::ApplyToSun(entry.WorldDirection, entry.Properties.Color, entry.Properties.Intensity);
			
			m_Lights.push_back(entry);
			
			// Check if this is the Sun Light (only first one found)
			if (!foundSunLight && 
				entry.Properties.Type == LightType::Directional && 
				entry.Properties.SunSky.IsSunLight) {
				
				foundSunLight = true;
				m_HasSunLight = true;
				m_SunLightDirection = entry.WorldDirection;
				m_SunLightColor = entry.Properties.Color;
				m_SunLightIntensity = entry.Properties.Intensity;
				m_SunLightIntensityMultiplier = entry.Properties.SunSky.SkyboxIntensityMultiplier;
				
				// Sync with SkyboxRenderer if link is enabled
				if (entry.Properties.SunSky.LinkToSkyboxRotation) {
					SkyboxRenderer::SetSyncWithSunLight(true);
					SkyboxRenderer::UpdateSunLightDirection(entry.WorldDirection);
					SkyboxRenderer::SetSunLightIntensityMultiplier(entry.Properties.SunSky.SkyboxIntensityMultiplier);
				} else {
					SkyboxRenderer::SetSyncWithSunLight(false);
				}
			}
		}
		
		// If no sun light found, disable sync
		if (!foundSunLight) {
			SkyboxRenderer::SetSyncWithSunLight(false);
		}

		if (emissive) CollectEmissive(scene, m_Lights);
		UpdateLightCounts();
	}

	bool LightSystem::HasDirectionalLight() const {
		return std::any_of(m_Lights.begin(), m_Lights.end(), [](const LightEntry& l) { return l.Properties.Type == LightType::Directional; });
	}

	// ============================================================================
	// EMISSIVE MESHES
	// ============================================================================

	// Emission of a whole surface. When it is not the same everywhere (masks, images...) the color is
	// zero and `map` tells where it glows (null until it has been baked: nothing is lit meanwhile).
	static glm::vec3 EmissionOf(const Ref<MaterialAsset>& asset, const MaterialInstance* instance, Ref<const EmissionMap>& map) {
		if (!asset) return glm::vec3(0.0f);
		if (asset->UsesNodeGraph()) {
			MaterialGraph::GraphRuntime* runtime = asset->GetGraphRuntime();
			if (!runtime || !runtime->GetCompiled().IsValid() || !runtime->GetCompiled().Emissive) return glm::vec3(0.0f);
			const auto* overrides = instance ? &instance->GetGraphParameters() : nullptr;
			bool exact = true;
			const glm::vec3 emission = MaterialGraph::EvaluateEmission(*asset->GetNodeGraph(), overrides, exact);
			if (exact) return emission;
			map = MaterialEmission::Get(asset, overrides);
			return glm::vec3(0.0f);
		}
		const float intensity = instance ? instance->GetEmissionIntensity() : asset->GetEmissionIntensity();
		if (intensity <= 0.0f) return glm::vec3(0.0f);
		glm::vec3 emission = (instance ? instance->GetEmissionColor() : asset->GetEmissionColor()) * intensity;
		if (asset->HasEmissionMap()) emission *= MaterialGraph::AverageImageColor(asset->GetEmissionPath(), true);
		return emission;
	}

	void LightSystem::CollectEmissive(Scene* scene, std::vector<LightEntry>& out) {
		const PostProcessConfig& config = PostProcessRenderer::GetConfig();
		if (!scene || !config.EmissiveLighting || config.EmissiveLightIntensity <= 0.0f) return;

		MaterialEmission::Process();

		struct Emitter { LightEntry Entry; float Power; };
		std::vector<Emitter> emitters;
		auto view = scene->GetAllEntitiesWith<TransformComponent, MeshComponent>();
		for (auto handle : view) {
			Entity entity{ handle, scene };
			auto& mc = entity.GetComponent<MeshComponent>();
			if (!mc.MeshModel || mc.Pieces || entity.HasComponent<LightComponent>() || scene->IsHidden(handle)) continue;
			MaterialComponent* material = entity.HasComponent<MaterialComponent>() ? &entity.GetComponent<MaterialComponent>() : nullptr;
			const bool perSubmesh = mc.HasPerSubmeshMaterials() && (!material || material->IsDefaultMaterial());
			Ref<const EmissionMap> map;
			const glm::vec3 whole = (!perSubmesh && material && material->Instance) ? EmissionOf(material->Instance->GetBaseAsset(), material->Instance.get(), map) : glm::vec3(0.0f);
			if (!perSubmesh && !map && whole.x + whole.y + whole.z <= 0.0f) continue;

			const glm::mat4 world = scene->GetWorldTransform(entity);
			const auto& meshes = mc.MeshModel->GetMeshes();
			auto add = [&](const glm::vec3& emission, const glm::vec3& mn, const glm::vec3& mx, bool uniform) {
				const float peak = std::max(emission.x, std::max(emission.y, emission.z));
				if (peak < 0.02f) return;
				// Local box -> world oriented box
				const glm::vec3 center = (mn + mx) * 0.5f, half = glm::max((mx - mn) * 0.5f, glm::vec3(1e-3f));
				glm::vec3 axis[3];
				float length[3];
				for (int i = 0; i < 3; i++) {
					axis[i] = glm::vec3(world[i]) * half[i];
					length[i] = std::max(glm::length(axis[i]), 1e-3f);
				}
				const int longest = length[0] >= length[1] && length[0] >= length[2] ? 0 : (length[1] >= length[2] ? 1 : 2);
				if (length[longest] > 60.0f) return;   // sky domes, terrain...: not a local light
				// Long emitters (tubes, strips) become a row of boxes: one center point cannot light their whole length
				const float second = std::max(longest == 0 ? 0.0f : length[0], std::max(longest == 1 ? 0.0f : length[1], longest == 2 ? 0.0f : length[2]));
				const int pieces = std::clamp(static_cast<int>(length[longest] / std::max(second, 0.05f) * 0.5f + 0.5f), 1, 4);
				const glm::vec3 worldCenter = glm::vec3(world * glm::vec4(center, 1.0f));
				const glm::vec3 unit = axis[longest] / length[longest];
				const float pieceHalf = length[longest] / static_cast<float>(pieces);
				for (int p = 0; p < pieces; p++) {
					LightEntry entry;
					entry.EntityID = entity.GetUUID();
					entry.EntityHandle = static_cast<uint32_t>(handle);
					entry.WorldPosition = worldCenter + unit * (-length[longest] + pieceHalf * (2.0f * p + 1.0f));
					entry.WorldDirection = glm::vec3(0.0f, -1.0f, 0.0f);
					float l[3] = { length[0], length[1], length[2] };
					l[longest] = pieceHalf;
					entry.UniformEmission = uniform;
					auto& props = entry.Properties;
					props.Type = LightType::Area;
					props.Color = emission / peak;
					props.Intensity = peak * config.EmissiveLightIntensity;
					props.BoxAxisX = axis[0] / length[0] * l[0];
					props.BoxAxisY = axis[1] / length[1] * l[1];
					props.BoxHalfZ = l[2];
					const float area = 4.0f * (l[0] * l[1] + l[1] * l[2] + l[2] * l[0]) / 1.5f;   // mean projected area
					// Distance where its irradiance drops under what a lit scene can show
					props.Range = std::clamp(std::sqrt(props.Intensity * area / 0.01f), 2.0f, 80.0f);
					props.CastShadows = false;
					entry.IsActive = entry.IsVisible = true;
					emitters.push_back({ std::move(entry), props.Intensity * area });
				}
			};

			// Only the part that glows becomes a light
			auto addMap = [&](const std::vector<Ref<Mesh>>& parts, const Ref<const EmissionMap>& emission) {
				const EmissiveRegion region = MaterialEmission::RegionOf(parts, emission);
				if (region.Valid) add(region.Radiance, region.Min, region.Max, false);
			};

			if (perSubmesh) {
				for (size_t i = 0; i < meshes.size(); i++) {
					Ref<MaterialAsset> sub = mc.GetSubmeshMaterial(static_cast<uint32_t>(i));
					if (!sub) continue;
					Ref<const EmissionMap> subMap;
					const glm::vec3 emission = EmissionOf(sub, nullptr, subMap);
					if (subMap) addMap({ meshes[i] }, subMap);
					else add(emission, meshes[i]->GetAABBMin(), meshes[i]->GetAABBMax(), false);   // (other submeshes may differ)
				}
			}
			else if (map) addMap(meshes, map);
			else if (!meshes.empty()) {
				glm::vec3 mn(1e30f), mx(-1e30f);
				for (const auto& m : meshes) { mn = glm::min(mn, m->GetAABBMin()); mx = glm::max(mx, m->GetAABBMax()); }
				// (the emission map of a classic material is only known as an average)
				const Ref<MaterialAsset> base = material->Instance->GetBaseAsset();
				add(whole, mn, mx, base && (base->UsesNodeGraph() || !base->HasEmissionMap()));
			}
		}

		std::sort(emitters.begin(), emitters.end(), [](const Emitter& a, const Emitter& b) { return a.Power > b.Power; });
		if (emitters.size() > kMaxEmissiveLights) emitters.resize(kMaxEmissiveLights);
		for (size_t i = 0; i < emitters.size(); i++) {
			emitters[i].Entry.Properties.CastShadows = i < static_cast<size_t>(std::max(config.EmissiveShadows, 0));
			out.push_back(std::move(emitters[i].Entry));
		}
	}

	void LightSystem::ClearLights() {
		m_Lights.clear();
		m_DirectionalCount = 0;
		m_PointCount = 0;
		m_SpotCount = 0;
		
		m_HasSunLight = false;
		SkyboxRenderer::SetSyncWithSunLight(false);
	}

	void LightSystem::CullLights(const ViewFrustum& frustum) {
		for (auto& light : m_Lights) {
			light.IsVisible = IsLightVisible(light, frustum);
		}
	}

	LightingData LightSystem::GetLightingData() const {
		LightingData data;
		data.AmbientColor = m_AmbientColor;
		data.AmbientIntensity = m_AmbientIntensity;
		data.DirectionalLightCount = 0;
		data.PointLightCount = 0;
		data.SpotLightCount = 0;
		
		// Sun light data
		data.HasSunLight = m_HasSunLight;
		data.SunDirection = m_SunLightDirection;
		data.SunColor = m_SunLightColor;
		data.SunIntensity = m_SunLightIntensity;
		
		data.Lights.reserve(m_Lights.size());
		
		for (const auto& light : m_Lights) {
			if (!light.IsActive || !light.IsVisible) continue;
			
			LightData gpuData = light.Properties.ToGPUData(light.WorldPosition, light.WorldDirection);
			data.Lights.push_back(gpuData);
			
			switch (light.Properties.Type) {
				case LightType::Directional:
					data.DirectionalLightCount++;
					break;
				case LightType::Point:
					data.PointLightCount++;
					break;
				case LightType::Spot:
					data.SpotLightCount++;
					break;
				default:
					break;
			}
		}
		
		return data;
	}

	uint32_t LightSystem::GetVisibleLightCount() const {
		uint32_t count = 0;
		for (const auto& light : m_Lights) {
			if (light.IsActive && light.IsVisible) {
				count++;
			}
		}
		return count;
	}

	void LightSystem::UpdateLightCounts() {
		m_DirectionalCount = 0;
		m_PointCount = 0;
		m_SpotCount = 0;
		
		for (const auto& light : m_Lights) {
			switch (light.Properties.Type) {
				case LightType::Directional:
					m_DirectionalCount++;
					break;
				case LightType::Point:
					m_PointCount++;
					break;
				case LightType::Spot:
					m_SpotCount++;
					break;
				default:
					break;
			}
		}
	}

	bool LightSystem::IsLightVisible(const LightEntry& light, const ViewFrustum& frustum) const {
		// Directional lights are always visible
		if (light.Properties.Type == LightType::Directional) {
			return true;
		}
		
		// Point and spot lights: check sphere against frustum
		float radius = light.Properties.Range;
		return frustum.IntersectsSphere(light.WorldPosition, radius);
	}

} // namespace Lunex
