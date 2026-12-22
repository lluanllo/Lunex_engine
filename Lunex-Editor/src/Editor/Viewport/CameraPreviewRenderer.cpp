#include "stpch.h"
#include "CameraPreviewRenderer.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Camera/EditorCamera.h"
#include "Renderer/Framebuffer.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"

#include <algorithm>

namespace Lunex {

	void CameraPreviewRenderer::Init() {
		FramebufferSpecification spec;
		spec.Attachments = { FramebufferTextureFormat::RGBA8, FramebufferTextureFormat::Depth };
		spec.Width = 400;
		spec.Height = 225;
		m_Framebuffer = Framebuffer::Create(spec);
	}

	void CameraPreviewRenderer::Render(Scene& scene, Entity camera, const EditorCamera& editorCamera) {
		if (!camera || !camera.HasComponent<CameraComponent>() || !m_Framebuffer) return;

		// 320 wide, the height from the camera aspect
		float aspect = camera.GetComponent<CameraComponent>().Camera.GetAspectRatio();
		if (aspect <= 0.0f) aspect = 16.0f / 9.0f;
		const uint32_t width = 320;
		const uint32_t height = std::clamp(static_cast<uint32_t>(width / aspect), 100u, 400u);
		const auto& spec = m_Framebuffer->GetSpecification();
		if (spec.Width != width || spec.Height != height) m_Framebuffer->Resize(width, height);

		if (RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan) {
			RenderOpenGL(scene, camera, editorCamera, width, height);
			return;
		}
		const auto& lens = camera.GetComponent<CameraComponent>();
		const glm::mat4 world = scene.GetCameraTransform(camera);
		VulkanRenderView view;
		view.ViewID = VulkanViewID;
		view.Width = width;
		view.Height = height;
		view.Projection = lens.Camera.GetProjection();
		view.View = glm::inverse(world);
		view.CameraPosition = glm::vec3(world[3]);
		view.LensRadius = lens.GetLensRadius();
		view.LensFocus = lens.FocusDistance;
		view.LensBlades = lens.ApertureBlades;
		view.DrawGrid = false;
		view.DrawOverlays2D = false;   // the game's sprites and text are seen, the editor's icons are not
		VulkanSceneRenderer::Get().Render(scene, view);
	}

	void CameraPreviewRenderer::RenderOpenGL(Scene& scene, Entity camera, const EditorCamera& editorCamera, uint32_t width, uint32_t height) {
		auto& cameraComponent = camera.GetComponent<CameraComponent>();
		const glm::mat4 world = scene.GetCameraTransform(camera);

		int previousViewport[4] = {};
		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) cmdList->GetViewport(previousViewport);

		// Always forward: the deferred path would overwrite the main view's buffers
		const bool deferred = DeferredRenderer::IsEnabled();
		DeferredRenderer::SetEnabled(false);

		m_Framebuffer->Bind();
		if (cmdList) {
			cmdList->SetViewport(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
			cmdList->SetClearColor({ 0.15f, 0.15f, 0.18f, 1.0f });
			cmdList->Clear();
		}

		SkyboxRenderer::RenderGlobalSkybox(cameraComponent.Camera, world);

		Renderer3D::BeginScene(cameraComponent.Camera, world);
		Renderer3D::UpdateLights(&scene);
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, MeshComponent>()) {
			Entity e{ id, &scene };
			auto& mesh = e.GetComponent<MeshComponent>();
			const glm::mat4 transform = scene.GetWorldTransform(e);
			if (e.HasComponent<MaterialComponent>()) Renderer3D::DrawMesh(transform, mesh, e.GetComponent<MaterialComponent>(), -1);
			else Renderer3D::DrawModel(transform, mesh.MeshModel, mesh.Color, -1);
		}
		Renderer3D::EndScene();

		Renderer2D::BeginScene(cameraComponent.Camera, world);
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, SpriteRendererComponent>()) {
			Entity e{ id, &scene };
			Renderer2D::DrawSprite(scene.GetWorldTransform(e), e.GetComponent<SpriteRendererComponent>(), -1);
		}
		Renderer2D::EndScene();

		m_Framebuffer->Unbind();
		DeferredRenderer::SetEnabled(deferred);
		if (cmdList) {
			cmdList->SetViewport(static_cast<float>(previousViewport[0]), static_cast<float>(previousViewport[1]),
				static_cast<float>(previousViewport[2]), static_cast<float>(previousViewport[3]));
		}
		// The main view's camera buffers again for what is drawn after (overlays)
		if (deferred) {
			DeferredRenderer::BeginScene(editorCamera);
			DeferredRenderer::EndScene();
		}
	}

}
