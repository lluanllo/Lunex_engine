#include "stpch.h"
#include "ViewportRenderPasses.h"
#include "OpenGLWireframe.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Camera/EditorCamera.h"
#include "Scene/Systems/SceneRenderSystem.h"
#include "Renderer/Framebuffer.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Core/FrameProfiler.h"
#include "RHI/RHI.h"

namespace Lunex::ViewportRenderPasses {

	namespace {
		bool IsVulkan() { return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan; }

		// Sky, sprites and particles: before post-processing (bloom reaches them)
		void DrawPostLighting(SceneRenderSystem& renderSystem, Scene& scene, SceneMode mode, EditorCamera& camera) {
			if (mode != SceneMode::Play) { renderSystem.RenderPostLighting(camera); return; }
			Entity gameCamera = scene.GetPrimaryCameraEntity();
			if (gameCamera)
				renderSystem.RenderPostLightingRuntime(gameCamera.GetComponent<CameraComponent>().Camera, scene.GetCameraTransform(gameCamera));
		}
	}

	void BeginFrame(Framebuffer& target, const glm::vec2& size) {
		Renderer2D::ResetStats();
		Renderer3D::ResetStats();
		DeferredRenderer::ResetStats();

		// Shadows are rendered inside SceneRenderSystem::RenderScene, with the target bound after
		target.Bind();
		if (auto* commands = RHI::GetImmediateCommandList()) {
			commands->SetViewport(0.0f, 0.0f, size.x, size.y);
			// Without an HDRI the sky is the background colour
			const glm::vec4 clear = SkyboxRenderer::HasEnvironmentLoaded()
				? glm::vec4(0.1f, 0.1f, 0.1f, 1.0f) : glm::vec4(SkyboxRenderer::GetBackgroundColor(), 1.0f);
			commands->SetClearColor(clear);
			commands->Clear();
		}
		target.ClearAttachment(1, -1);

		if (IsVulkan()) VulkanSceneRenderer::Get().Clear2D();
	}

	void AfterSceneUpdate(Scene& scene, SceneMode mode, EditorCamera& camera, const Ref<Framebuffer>& target,
		ViewportShading shading, const EntitySelection& selection) {
		const bool vulkan = IsVulkan();
		const bool deferred = !vulkan && DeferredRenderer::IsEnabled();
		const bool wires = !vulkan && mode != SceneMode::Play && shading != ViewportShading::Rendered;
		if (!vulkan && !deferred) {   // forward OpenGL drew everything in the scene update
			if (wires) OpenGLWireframe::Draw(scene, camera, selection, shading);
			return;
		}

		// GPU timings are OpenGL queries; the Vulkan renderer reports its own
		const bool gpu = !vulkan;
		SceneRenderSystem* renderSystem = scene.GetSystem<SceneRenderSystem>();

		if (deferred) { ProfileScope scope("Lighting", gpu); DeferredRenderer::ExecuteLightingPass(target); }
		if (renderSystem) { ProfileScope scope("Sky, sprites, particles", gpu); DrawPostLighting(*renderSystem, scene, mode, camera); }
		if (deferred) { ProfileScope scope("Post-processing", gpu); DeferredRenderer::ExecutePostProcessing(target); }
		if (wires) {
			ProfileScope scope("Wireframe", gpu);
			target->Bind();
			OpenGLWireframe::Draw(scene, camera, selection, shading);
		}
		// Billboards, gizmos and frustums: after post-processing (no bloom), never in the game
		if (renderSystem && mode != SceneMode::Play) {
			ProfileScope scope("Editor overlays", gpu);
			renderSystem->RenderPostLightingOverlays(camera);
		}
	}

	void ReportCounters() {
		FrameProfiler::RenderCounters counters;
		if (IsVulkan()) {
			const auto& vk = VulkanSceneRenderer::Get().GetStats();
			counters.GeometryDrawCalls = vk.DrawCalls + vk.ShadowDrawCalls;
			counters.Meshes = vk.Meshes;
			counters.CulledMeshes = vk.Culled;
			counters.Triangles = vk.Triangles;
			FrameProfiler::ReportGpuTime("Vulkan scene", vk.GpuMs);
		}
		else {
			const auto deferred = DeferredRenderer::GetStats();
			const auto stats3D = Renderer3D::GetStats();
			counters.GeometryDrawCalls = deferred.GeometryDrawCalls + stats3D.DrawCalls;
			counters.LightingDrawCalls = deferred.LightingDrawCalls;
			counters.Meshes = deferred.MeshCount + stats3D.MeshCount;
			counters.CulledMeshes = deferred.CulledMeshes;
			counters.Triangles = static_cast<uint64_t>(deferred.TriangleCount) + stats3D.TriangleCount;
		}
		const auto stats2D = Renderer2D::GetStats();
		counters.DrawCalls2D = stats2D.DrawCalls;
		counters.Quads2D = stats2D.QuadCount;
		FrameProfiler::SetRenderCounters(counters);
	}

}
