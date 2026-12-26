#include "stpch.h"
#include "ParticleGatherer.h"

#include "Renderer/Vulkan/SceneRenderer/Particles/GpuParticles.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/MaterialDescriptors.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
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
				(ps.Lit ? GPUEmitter::kLit : 0) | (ps.AdditiveBlend ? GPUEmitter::kAdditive : 0) | (ps.Program ? GPUEmitter::kProgram : 0), entity, static_cast<int>(ps.Gpu.Id * 2654435761ull & 0x7FFFFFFF), 0);
			return g;
		}
	}

	void GatherParticles(Scene& scene, const VulkanRenderView& view, const GpuParticles& particles, SceneFrameData& data) {
		if (view.ViewID >= kPreviewFirstView) return;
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
