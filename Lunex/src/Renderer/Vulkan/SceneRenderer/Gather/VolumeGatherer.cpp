#include "stpch.h"
#include "VolumeGatherer.h"

#include "Renderer/Sky/Lightning.h"
#include "Renderer/Sky/SkyState.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		struct Candidate {
			GPUVolume Volume;
			float Distance = 0.0f;
		};

		// The world box around the [-1, 1] cube of a volume
		void BoundsOf(const glm::mat4& localToWorld, glm::vec3& mn, glm::vec3& mx) {
			mn = glm::vec3(1e30f);
			mx = glm::vec3(-1e30f);
			for (int c = 0; c < 8; c++) {
				const glm::vec3 corner((c & 1) ? 1.0f : -1.0f, (c & 2) ? 1.0f : -1.0f, (c & 4) ? 1.0f : -1.0f);
				const glm::vec3 w = glm::vec3(localToWorld * glm::vec4(corner, 1.0f));
				mn = glm::min(mn, w);
				mx = glm::max(mx, w);
			}
		}

		float DistanceTo(const glm::vec3& camera, const glm::vec3& mn, const glm::vec3& mx) {
			return glm::length(glm::clamp(camera, mn, mx) - camera);
		}

		void AddComponentVolumes(Scene& scene, const glm::vec3& camera, std::vector<Candidate>& out) {
			for (auto e : scene.GetAllEntitiesWith<TransformComponent, VolumeComponent>()) {
				Entity entity{ e, &scene };
				const VolumeComponent& vc = entity.GetComponent<VolumeComponent>();
				if ((vc.Density <= 0.0f && vc.EmissionStrength <= 0.0f) || scene.IsHidden(e)) continue;
				// A unit shape (side 1, like the unit cube mesh) stretched by the transform
				const glm::mat4 localToWorld = scene.GetWorldTransform(entity) * glm::scale(glm::mat4(1.0f), glm::vec3(0.5f));
				if (std::abs(glm::determinant(localToWorld)) < 1e-12f) continue;
				Candidate c;
				GPUVolume& v = c.Volume;
				v.LocalToWorld = localToWorld;
				v.WorldToLocal = glm::inverse(localToWorld);
				glm::vec3 mn, mx;
				BoundsOf(localToWorld, mn, mx);
				v.BoundsMin = glm::vec4(mn, vc.Shape == VolumeComponent::VolumeShape::Sphere ? 1.0f : 0.0f);
				v.BoundsMax = glm::vec4(mx, glm::clamp(vc.EdgeSoftness, 0.0f, 1.0f));
				v.Scatter = glm::vec4(glm::clamp(vc.Color, glm::vec3(0.0f), glm::vec3(1.0f)), std::max(vc.Density, 0.0f));
				v.Emission = glm::vec4(glm::max(vc.EmissionColor, glm::vec3(0.0f)) * std::max(vc.EmissionStrength, 0.0f), 0.0f);
				v.Noise = glm::vec4(vc.NoiseOffset, std::max(vc.NoiseScale, 0.0f));
				v.Params = glm::vec4(glm::clamp(vc.NoiseStrength, 0.0f, 1.0f), glm::clamp(vc.Anisotropy, -0.95f, 0.95f), static_cast<float>(std::abs(vc.Seed) % 65536), 0.0f);
				c.Distance = DistanceTo(camera, mn, mx);
				out.push_back(c);
			}
		}

		void AddParticleVolumes(Scene& scene, const glm::vec3& camera, std::vector<Candidate>& out, std::vector<glm::vec4>& particles) {
			using PSC = ParticleSystemComponent;
			for (auto e : scene.GetAllEntitiesWith<PSC>()) {
				Entity entity{ e, &scene };
				const PSC& ps = entity.GetComponent<PSC>();
				if (ps.Mode != PSC::RenderMode::Volume || ps.Particles.empty() || ps.VolumeDensity <= 0.0f || scene.IsHidden(e)) continue;
				const glm::mat4 emitter = ps.WorldSpace ? glm::mat4(1.0f) : scene.GetWorldTransform(entity);
				const float scale = ps.WorldSpace ? 1.0f : glm::length(glm::vec3(emitter[0]));
				const size_t first = particles.size() / 2;
				glm::vec3 mn(1e30f), mx(-1e30f);
				float radii = 0.0f;
				for (const auto& p : ps.Particles) {
					if (particles.size() / 2 >= kMaxVolumeParticles) break;
					const float t = std::clamp(p.Age / std::max(p.Life, 1e-4f), 0.0f, 1.0f);
					const float radius = p.Size * glm::mix(1.0f, ps.EndSizeScale, t) * scale;
					const float density = ps.VolumeDensity * std::max(p.Color.a, 0.0f);
					if (radius <= 1e-4f || density <= 0.0f) continue;
					const glm::vec3 pos = ps.WorldSpace ? p.Position : glm::vec3(emitter * glm::vec4(p.Position, 1.0f));
					particles.emplace_back(pos, radius);
					particles.emplace_back(glm::clamp(glm::vec3(p.Color), glm::vec3(0.0f), glm::vec3(1.0f)), density);
					mn = glm::min(mn, pos - radius);
					mx = glm::max(mx, pos + radius);
					radii += radius;
				}
				const size_t count = particles.size() / 2 - first;
				if (count == 0) continue;
				// The brick covers the box around the puffs (a little more: the edge voxels stay empty)
				const glm::vec3 center = (mn + mx) * 0.5f, half = glm::max((mx - mn) * 0.52f, glm::vec3(1e-3f));
				Candidate c;
				GPUVolume& v = c.Volume;
				v.LocalToWorld = glm::translate(glm::mat4(1.0f), center) * glm::scale(glm::mat4(1.0f), half);
				v.WorldToLocal = glm::inverse(v.LocalToWorld);
				v.BoundsMin = glm::vec4(center - half, 2.0f);
				v.BoundsMax = glm::vec4(center + half, 0.0f);
				v.Scatter = glm::vec4(1.0f, 1.0f, 1.0f, ps.VolumeDensity);
				v.Emission = glm::vec4(glm::vec3(std::max(ps.VolumeGlow, 0.0f)), 1.0f);
				// Noise features about half a puff wide
				v.Noise = glm::vec4(0.0f, 0.0f, 0.0f, 2.0f / std::max(radii / static_cast<float>(count), 1e-3f));
				v.Params = glm::vec4(glm::clamp(ps.VolumeNoise, 0.0f, 1.0f), glm::clamp(ps.VolumeAnisotropy, -0.95f, 0.95f), static_cast<float>(static_cast<uint32_t>(e) % 65536), 0.0f);
				v.Particles = glm::ivec4(static_cast<int>(first), static_cast<int>(count), 0, 0);
				c.Distance = DistanceTo(camera, center - half, center + half);
				out.push_back(c);
			}
		}
	}

	namespace {
		void GatherClouds(SceneFrameData& data) {
			const WorldClouds::State& world = WorldClouds::Get();
			const CloudParams& c = world.Params;
			if (!world.Enabled || (c.Coverage <= 0.0f && c.Cirrus <= 0.0f && !world.Map)) return;
			CloudSettings& s = data.Clouds;
			s.Enabled = true;
			s.Ground = c.Ground;
			s.Base = s.Ground + std::max(c.Altitude, 50.0f);
			s.Thickness = std::max(c.Thickness, 50.0f);
			s.Coverage = glm::clamp(c.Coverage, 0.0f, 1.0f);
			s.Type = glm::clamp(c.Type, 0.0f, 1.0f);
			s.Density = std::max(c.Density, 0.0f);
			s.Detail = glm::clamp(c.Detail, 0.0f, 0.95f);
			s.Cirrus = glm::clamp(c.Cirrus, 0.0f, 1.0f);
			s.ShapeSize = std::max(c.ShapeScale, 0.1f) * 1000.0f;
			s.WeatherSize = std::max(c.WeatherScale, 1.0f) * 1000.0f;
			s.Haze = std::max(c.Haze, 1.0f) * 1000.0f;
			s.Shadow = glm::clamp(c.Shadow, 0.0f, 1.0f);
			s.Color = glm::clamp(c.Color, glm::vec3(0.0f), glm::vec3(1.0f));
			s.Absorption = glm::clamp(c.Absorption, 0.0f, 1.0f);
			s.AbsorptionColor = glm::clamp(c.AbsorptionColor, glm::vec3(0.0f), glm::vec3(1.0f));
			s.Variation = glm::clamp(c.Variation, 0.0f, 1.0f);
			s.Wind = -world.Drift;   // (the pattern goes with the wind: it is read upwind)
			s.Seed = c.Seed;
			s.Map = world.Map;
			s.MapCenter = c.MapCenter;
			s.MapSize = std::max(c.MapSize, 0.1f) * 1000.0f;
			// A sky whose sun does not light the scene (a painted light does): that sun still lights the clouds, and they
			// put no shadow on the scene
			if (const DaySkyFrame& sky = WorldDaySky::Get(); sky.Active && !sky.LightsScene && !sky.FollowsLight) {
				s.ToSun = glm::normalize(sky.State.LightFrom);
				s.SunColor = sky.State.LightColor * sky.State.LightIntensity;
				return;
			}
			// Their sun: the light with the scene's sun shadow, or the first directional one
			int sun = data.SunIndex;
			for (size_t i = 0; sun < 0 && i < data.Lights.size(); i++)
				if (static_cast<int>(data.Lights[i].DirType.w) == 0) sun = static_cast<int>(i);
			if (sun < 0) return;
			const GPULight& light = data.Lights[sun];
			s.SunLight = sun;
			s.ToSun = -glm::normalize(glm::vec3(light.DirType));
			s.SunColor = glm::vec3(light.Color) * light.Color.w;
		}

		// The lightning of the clouds. While it shines more than the sun of the scene, that light is the lightning's: with its
		// shadows, and the clouds under it hide nothing
		void GatherLightning(const VulkanRenderView& view, SceneFrameData& data) {
			const LightningStrike* strike = data.Clouds.Enabled && view.DrawSky && view.ViewID < kPreviewFirstView ? WorldLightning::Now() : nullptr;
			if (!strike) return;
			const float power = strike->Brightness() * strike->Power * std::max(WorldClouds::Get().Params.LightningPower, 0.0f);
			const glm::vec3 color(0.72f, 0.82f, 1.0f);
			data.Clouds.Flash = strike->ID;
			data.Flash = glm::vec4(color * power * 5.0f, 1.0f);
			data.FlashAt = glm::vec4(strike->At, 0.0f);
			data.FlashFoot = glm::vec4(strike->Foot, strike->Bolt ? static_cast<float>(strike->Seed % 65536u) : -1.0f);
			int sun = data.SunIndex;
			for (size_t i = 0; sun < 0 && i < data.Lights.size(); i++)
				if (static_cast<int>(data.Lights[i].DirType.w) == 0) sun = static_cast<int>(i);
			if (sun < 0 || power <= 0.0f) return;
			GPULight& light = data.Lights[sun];
			glm::vec3 to = view.CameraPosition - strike->At;
			const float away = std::max(glm::length(to) / 1500.0f, 0.6f), given = 4.5f * power / (away * away);
			const float had = light.Color.w * std::max(light.Color.r, std::max(light.Color.g, light.Color.b)) * (1.0f - data.Clouds.Coverage * data.Clouds.Shadow * 0.8f);
			if (given <= had) return;
			// (never so low that its shadows go on for ever)
			to.y = std::min(to.y, -0.2f * glm::length(glm::vec2(to.x, to.z)) - 1.0f);
			light.DirType = glm::vec4(glm::normalize(to), light.DirType.w);
			light.Color = glm::vec4(color, given + had);
			data.Clouds.SunLight = -1;
		}
	}

	void GatherVolumes(Scene& scene, const VulkanRenderView& view, SceneFrameData& data) {
		if (!view.PostProcess) return;   // previews: clear air, as with the World Volume
		if (view.DrawSky || view.ViewID < kPreviewFirstView) GatherClouds(data);   // (a preview without sky: a studio)
		GatherLightning(view, data);
		std::vector<Candidate> found;
		AddComponentVolumes(scene, view.CameraPosition, found);
		AddParticleVolumes(scene, view.CameraPosition, found, data.VolumeParticles);
		if (found.size() > static_cast<size_t>(kMaxVolumes)) {
			std::partial_sort(found.begin(), found.begin() + kMaxVolumes, found.end(), [](const Candidate& a, const Candidate& b) { return a.Distance < b.Distance; });
			found.resize(kMaxVolumes);
		}
		for (const Candidate& c : found) data.Volumes.push_back(c.Volume);
	}

	void PackVolumes(const SceneFrameData& data, std::vector<uint8_t>& bytes) {
		GPUVolumeHeader header;
		header.Count.x = static_cast<int>(data.Volumes.size());
		const size_t particles = std::max<size_t>(data.VolumeParticles.size(), 2) * sizeof(glm::vec4);
		bytes.assign(sizeof(header) + kMaxVolumes * sizeof(GPUVolume) + particles, 0);
		std::memcpy(bytes.data(), &header, sizeof(header));
		if (!data.Volumes.empty()) std::memcpy(bytes.data() + sizeof(header), data.Volumes.data(), data.Volumes.size() * sizeof(GPUVolume));
		if (!data.VolumeParticles.empty())
			std::memcpy(bytes.data() + sizeof(header) + kMaxVolumes * sizeof(GPUVolume), data.VolumeParticles.data(), data.VolumeParticles.size() * sizeof(glm::vec4));
	}

}
