#include "stpch.h"
#include "ParticleGatherer.h"

#include "Renderer/Vulkan/SceneRenderer/Particles/GpuParticles.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/MaterialDescriptors.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/ForceFieldSystem.h"
#include "Scene/Systems/ParticleSystem.h"
#include "Log/Log.h"

#include <algorithm>
#include <cmath>

namespace Lunex::VulkanScene {

	namespace {
		using PSC = ParticleSystemComponent;

		GPUEmitter Describe(const PSC& ps, const glm::mat4& world, int entity) {
			GPUEmitter g;
			g.World = world;
			g.Inverse = glm::inverse(world);
			const auto color = [&](const glm::vec4& c) { return glm::vec4(glm::vec3(c) * ps.Intensity, c.a); };
			g.StartColor = color(ps.StartColor);
			g.MidColor = color(ps.MidColor);
			g.EndColor = color(ps.EndColor);
			g.Life = glm::vec4(ps.Lifetime, ps.Speed);
			g.Size = glm::vec4(ps.StartSize, ps.EndSizeScale, ps.Stretch);
			g.Look = glm::vec4(ps.FadeIn, ps.BreakUp, ps.Softness, ps.MidPoint);
			g.Spin = glm::vec4(glm::radians(ps.AngularSpeed), ps.InheritVelocity, ps.CollisionRadius);
			g.Shape = glm::vec4(static_cast<float>(ps.Shape), ps.ShapeRadius, glm::radians(ps.ConeAngle), ps.WorldSpace ? 1.0f : 0.0f);
			g.Box = glm::vec4(ps.BoxSize, 0.0f);
			g.Forces = glm::vec4(-9.81f * ps.GravityScale, ps.Drag, ps.Bounce, ps.GroundHeight);
			g.Turbulence = glm::vec4(ps.Turbulence, 1.0f / std::max(ps.TurbulenceSize, 1e-3f), ps.TurbulenceSpeed, 0.0f);
			g.GasPull.x = std::max(ps.GasPull, 0.0f);   // (the rest is GatherGas's)
			g.Sheet = glm::vec4(static_cast<float>(std::max(ps.SheetColumns, 1)), static_cast<float>(std::max(ps.SheetRows, 1)), ps.SheetCycles, ps.SheetRandomStart ? 1.0f : 0.0f);
			g.Time = glm::vec4(0.0f, 0.0f, glm::radians(ps.StartRotation));
			g.Flags = glm::ivec4((ps.CollideWithGround ? GPUEmitter::kGround : 0) | (ps.CollideWithScene ? GPUEmitter::kScene : 0) |
				(ps.Lit ? GPUEmitter::kLit : 0) | (ps.AdditiveBlend ? GPUEmitter::kAdditive : 0) | (ps.Program ? GPUEmitter::kProgram : 0) | (ps.Mode == PSC::RenderMode::Mesh ? GPUEmitter::kMesh : 0), entity, static_cast<int>(ps.Gpu.Id * 2654435761ull & 0x7FFFFFFF), 0);
			return g;
		}

		constexpr size_t kMostLit = 256;   // lamps of particles in a frame
	}

	float ParticleReach(const PSC& ps, const glm::mat4& world) {
		const float life = std::max(ps.Lifetime.x, ps.Lifetime.y), speed = std::max(std::abs(ps.Speed.x), std::abs(ps.Speed.y));
		// (the drag stops them after a while)
		const float time = ps.Drag > 0.01f ? (1.0f - std::exp(-ps.Drag * life)) / ps.Drag : life;
		float reach = ps.Shape == PSC::EmitterShape::Box ? glm::length(ps.BoxSize) * 0.5f : ps.ShapeRadius;
		if (ps.Program) {
			reach = 0.0f;
			for (const ParticleProgram::Birth& b : ps.Program->Births) reach = std::max(reach, glm::length(b.Position));
			reach += glm::length(ps.Program->Wind) * life + 0.5f * glm::length(ps.Program->Push) * time * time;
		}
		reach *= std::max(glm::length(glm::vec3(world[0])), std::max(glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2]))));
		reach += speed * time + 0.5f * 9.81f * std::abs(ps.GravityScale) * time * time;
		return std::min(reach + std::max(ps.StartSize.x, ps.StartSize.y) * std::max(1.0f, ps.EndSizeScale), 60.0f);
	}

	void GatherParticleLights(Scene& scene, const VulkanRenderView& view, const GpuParticles& particles, SceneFrameData& data) {
		if (view.ViewID >= kPreviewFirstView) return;
		size_t room = kMostLit;
		ParticleSystem::ForEachEmitter(scene, [&](entt::entity e, PSC& ps) {
			if (ps.LightIntensity <= 0.0f || ps.LightCount <= 0 || scene.IsHidden(e)) return;
			const glm::mat4 world = scene.GetWorldTransform(Entity{ e, &scene });
			const auto add = [&](const glm::vec3& at, float t, float size, const glm::vec4& tint) {
				if (room == 0) return;
				// (as bright as they look: they come and go with it)
				const glm::vec4 look = ParticleSystem::ColorAt(ps, t) * tint;
				const glm::vec3 color = glm::max(glm::vec3(look), 0.0f) * glm::clamp(look.a, 0.0f, 1.0f) * ps.LightIntensity;
				const float power = std::max(color.r, std::max(color.g, color.b));
				if (!(power > 1e-3f)) return;
				const float range = std::clamp(std::sqrt(power / 0.02f), 0.5f, 40.0f);
				GPULight l;
				l.PosRange = glm::vec4(ps.WorldSpace ? at : glm::vec3(world * glm::vec4(at, 1.0f)), range);
				l.DirType = glm::vec4(0.0f, -1.0f, 0.0f, 1.0f);
				l.Color = glm::vec4(color / power, power * std::max(range * range * 0.01f, 1.0f));
				l.Cone = glm::vec4(1.0f, 0.0f, -1.0f, 1.0f);
				l.Axis = glm::vec4(0.0f, 0.0f, 0.0f, std::min(size * 0.5f, range * 0.25f));
				data.Lights.push_back(l);
				room--;
			};
			if (ps.UsesGpu()) {
				for (const GpuParticles::Seen& s : particles.GetSeen(ps.Gpu.Id)) add(s.Position, s.Age / s.Life, s.Size, s.Tint);
				return;
			}
			const size_t apart = (ps.Particles.size() + ps.LightCount - 1) / ps.LightCount;
			for (size_t i = 0; i < ps.Particles.size(); i += apart) {
				const PSC::Particle& p = ps.Particles[i];
				add(p.Position, std::clamp(p.Age / p.Life, 0.0f, 1.0f), p.Size, p.Tint);
			}
		});
	}

	void GatherParticles(Scene& scene, const VulkanRenderView& view, const GpuParticles& particles, SceneFrameData& data) {
		if (view.ViewID >= kPreviewFirstView) return;
		data.Fields = ForceFieldSystem::Gather(scene, ForceField::Particles | ForceField::Gas);
		ParticleSystem::ForEachEmitter(scene, [&](entt::entity e, PSC& ps) {
			if (!ps.UsesGpu() || ps.Gpu.Id == 0 || scene.IsHidden(e)) return;
			const glm::mat4 world = scene.GetWorldTransform(Entity{ e, &scene });
			if (!(std::abs(glm::determinant(glm::mat3(world))) > 1e-12f)) return;   // flattened to nothing: it has no inverse
			ParticleEmitter& out = data.Emitters.emplace_back();
			out.Data = Describe(ps, world, static_cast<int>(e));
			out.Id = ps.Gpu.Id;
			out.Epoch = ps.Gpu.Epoch;
			out.Capacity = static_cast<uint32_t>(std::clamp(ps.MaxParticles, 1, PSC::kMaxGpuParticles));
			out.Seconds = ps.Gpu.Seconds;
			out.Born = static_cast<uint32_t>(std::max(ps.Gpu.Born, 0));
			out.Distance = glm::distance(view.CameraPosition, glm::vec3(world[3]));
			if (VulkanTexture2D* sprite = ToVulkan(ps.RuntimeTexture)) { out.Sprite = sprite; out.Data.Flags.x |= GPUEmitter::kTexture; }
			ps.Gpu.Seconds = 0.0f;
			ps.Gpu.Born = 0;
			out.Program = ps.Program;
			out.CastsShadow = ps.CastShadow && !ps.AdditiveBlend && ps.Mode == PSC::RenderMode::Billboard;   // (models: as any mesh)
			out.Reach = ParticleReach(ps, world);
			const glm::vec3 at(world[3]);
			for (const ForceField& f : data.Fields.Near(ForceField::Particles, at - out.Reach, at + out.Reach).Items) {
				out.Data.Flags.x |= GPUEmitter::kFields;
				// (how far it can take them)
				const float life = std::max(ps.Lifetime.x, ps.Lifetime.y), strength = std::abs(f.Data.Power.x);
				const bool pushes = static_cast<int>(f.Data.Axis.w) == static_cast<int>(ForceField::Kind::Push) || static_cast<int>(f.Data.Axis.w) == static_cast<int>(ForceField::Kind::Attract);
				out.Reach = std::min(out.Reach + (pushes ? 0.5f * strength * life * life : 1.5f * strength * life), 90.0f);
			}
			out.Mesh = ps.Mode == PSC::RenderMode::Mesh;
			out.Lights = ps.LightIntensity > 0.0f ? static_cast<uint32_t>(std::max(ps.LightCount, 0)) : 0;
			ps.Gpu.Alive = particles.GetAlive(ps.Gpu.Id);
		});
		// (stable: the emitters of an effect are drawn in the order they were joined)
		std::stable_sort(data.Emitters.begin(), data.Emitters.end(), [](const ParticleEmitter& a, const ParticleEmitter& b) { return a.Distance > b.Distance; });
		if (data.Emitters.size() > kMaxEmitters) {
			static bool s_Told = false;
			if (!s_Told) LNX_LOG_WARN("GPU particles: a view draws {0} emitters at most, the farthest of {1} are left out", kMaxEmitters, data.Emitters.size());
			s_Told = true;
			data.Emitters.erase(data.Emitters.begin(), data.Emitters.end() - kMaxEmitters);
		}
	}

}
