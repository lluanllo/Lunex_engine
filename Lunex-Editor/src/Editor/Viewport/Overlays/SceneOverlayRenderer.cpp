#include "stpch.h"
#include "Editor/Pose/PoseSession.h"
#include "SceneOverlayRenderer.h"
#include "DebugGizmos.h"
#include "Editor/Sculpt/SculptSession.h"

#include "Editor/Selection/EntitySelection.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Camera/EditorCamera.h"
#include "Scene/Systems/SceneRenderSystem.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/Framebuffer.h"
#include "Renderer/Outline/OutlineRenderer.h"
#include "RHI/RHI.h"

namespace Lunex {

	void SceneOverlayRenderer::Render(Scene& scene, SceneMode state, const EditorCamera& camera, const EntitySelection& selection,
		Framebuffer& target, const OverlaySettings& settings) {
		if (auto* renderSystem = scene.GetSystem<SceneRenderSystem>())
			renderSystem->GetSettings().BillboardLineWidth = settings.GizmoLineWidth;

		BeginCamera(scene, state, camera);
		if (!settings.Visible) { Renderer2D::EndScene(); return; }

		auto& outlines = OutlineRenderer::Get();
		if (outlines.IsInitialized()) DrawSelectionOutlines(scene, camera, selection, target, settings.OutlineColor);

		Renderer2D::SetLineWidth(settings.ColliderLineWidth);
		if (settings.Colliders2D) DebugGizmos::DrawColliders2D(scene, settings.Collider2DColor);
		DebugGizmos::DrawSkeletons(scene);
		if (settings.Colliders3D) DebugGizmos::DrawColliders3D(scene, settings.Collider3DColor);
		if (settings.Navigation) DebugGizmos::DrawNavigation(scene);
		if (state != SceneMode::Play) DebugGizmos::DrawGas(scene, selection.GetActive());
		if (state != SceneMode::Play) DebugGizmos::DrawJoints(scene, state == SceneMode::Edit ? selection.GetActive() : Entity{});
		if (state != SceneMode::Play) DebugGizmos::DrawBoneAttachment(scene, selection.GetActive());
		if (state != SceneMode::Play) DebugGizmos::DrawForceFields(scene, selection.GetActive());
		if (state != SceneMode::Play) DebugGizmos::DrawPostProcessZones(scene, selection.GetActive());
		if (state != SceneMode::Play) DebugGizmos::DrawDecal(scene, selection.GetActive());
		if (state == SceneMode::Edit) DebugGizmos::DrawLooseGround(scene, selection.GetActive());
		if (state == SceneMode::Edit && SculptSession::Get().IsSculpting() && SculptSession::Get().ShowMask) DebugGizmos::DrawTerrainMask(scene, selection.GetActive());
		if (state != SceneMode::Play) DebugGizmos::DrawSoftBody(scene, selection.GetActive());
		if (state != SceneMode::Play) DebugGizmos::DrawWater(scene, selection.GetActive());
		if (state == SceneMode::Edit) DebugGizmos::DrawCracks(scene, selection.GetActive());

		// Without the outline renderer: a plain rectangle around the active entity
		if (!outlines.IsInitialized()) {
			if (Entity active = selection.GetActive())
				Renderer2D::DrawRect(active.GetComponent<TransformComponent>().GetTransform(), glm::vec4(1.0f, 0.5f, 0.0f, 1.0f));
		}
		Renderer2D::EndScene();
	}

	void SceneOverlayRenderer::BeginCamera(Scene& scene, SceneMode state, const EditorCamera& camera) {
		if (state != SceneMode::Play) {
			Renderer2D::BeginScene(camera);
			Renderer2D::ResetStats();
			return;
		}
		// Playing: the lights of the game camera (OpenGL; the Vulkan renderer gathers its own camera and lights)
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) return;
		Entity gameCamera = scene.GetPrimaryCameraEntity();
		if (!gameCamera) return;
		Renderer3D::BeginScene(gameCamera.GetComponent<CameraComponent>().Camera, gameCamera.GetComponent<TransformComponent>().GetTransform());
		Renderer3D::UpdateLights(&scene);
		Renderer3D::EndScene();
	}

	void SceneOverlayRenderer::DrawSelectionOutlines(Scene& scene, const EditorCamera& camera, const EntitySelection& selection,
		Framebuffer& target, const glm::vec4& singleColor) {
		std::set<Entity> selected;
		for (const Entity& e : selection.GetAll()) if (!scene.IsHidden(e)) selected.insert(e);   // no outline of what is not drawn
		if (!selected.empty() && !PoseSession::Get().IsActive()) {   // Pose mode shows bones, not outlines
			auto& outlines = OutlineRenderer::Get();
			const uint64_t fbo = static_cast<uint64_t>(target.GetRendererID());
			const glm::mat4 viewProjection = camera.GetViewProjection();
			if (selected.size() == 1) {
				outlines.RenderSelectionOutline(&scene, selected, viewProjection, fbo, singleColor);
			}
			else {
				// Several: the active one light orange, the others dark orange
				Entity active = selection.GetActive();
				if (!selected.count(active)) active = {};
				std::set<Entity> others;
				for (const Entity& e : selected) if (e != active) others.insert(e);
				if (!others.empty()) outlines.RenderSelectionOutline(&scene, others, viewProjection, fbo, glm::vec4(0.80f, 0.45f, 0.10f, 1.0f));
				if (active) outlines.RenderSelectionOutline(&scene, { active }, viewProjection, fbo, glm::vec4(1.0f, 0.70f, 0.25f, 1.0f));
			}
		}
		target.Bind();   // the outline passes bind their own targets
	}

}
