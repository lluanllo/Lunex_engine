#include "stpch.h"
#include "Editor/HairComb/HairCombSession.h"
#include "Editor/Pose/PoseSession.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Editor/WeightPaint/WeightPaintSession.h"
#include "VulkanViewportView.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Camera/EditorCamera.h"
#include "Editor/Selection/EntitySelection.h"
#include "Editor/Selection/SelectionHierarchy.h"

namespace Lunex {

	namespace {
		constexpr size_t kMaxOutlined = 4096;

		void UseEditorCamera(VulkanRenderView& view, const EditorCamera& camera) {
			view.View = camera.GetViewMatrix();
			view.Projection = camera.GetProjection();
			view.CameraPosition = camera.GetPosition();
		}

		// Playing: the primary camera with its lens; without one, the editor camera
		void UseGameCamera(VulkanRenderView& view, Scene& scene, const EditorCamera& fallback) {
			Entity camera = scene.GetPrimaryCameraEntity();
			if (!camera) { UseEditorCamera(view, fallback); return; }
			const glm::mat4 world = scene.GetCameraTransform(camera);
			const auto& lens = camera.GetComponent<CameraComponent>();
			view.Projection = lens.Camera.GetProjection();
			view.View = glm::inverse(world);
			view.CameraPosition = glm::vec3(world[3]);
			view.LensRadius = lens.GetLensRadius();
			view.LensFocus = lens.FocusDistance;
			view.LensBlades = lens.ApertureBlades;
		}

		uint32_t WireframeMode(ViewportShading shading) {
			switch (shading) {
				case ViewportShading::RenderedWireframe: return 1;
				case ViewportShading::Wireframe:         return 2;
				case ViewportShading::TriangleGroups:    return 3;
				default:                                 return 0;
			}
		}

		void CollectOutlined(VulkanRenderView& view, Scene& scene, const EntitySelection& selection) {
			// The model being posed shows its bones, not an outline (Blender's pose mode)
			// (and the one being weight painted shows its weights, and the hair being combed itself)
			const Entity posed = PoseSession::Get().GetEntity();
			const Entity painted = WeightPaintSession::Get().GetEntity();
			const Entity combed = SculptSession::Get().IsHairCombing() ? HairCombSession::Get().GetEntity() : Entity{};
			for (Entity entity : SelectedWithDescendants(scene, selection, kMaxOutlined))
				if (entity != posed && entity != painted && entity != combed)
					view.Selected.push_back(static_cast<int>(static_cast<uint32_t>(entity)));
		}
	}

	VulkanRenderView BuildVulkanViewportView(Scene& scene, const EditorCamera& camera, const EntitySelection& selection,
		const ViewportViewRequest& request)
	{
		VulkanRenderView view;
		view.Width = static_cast<uint32_t>(request.Size.x);
		view.Height = static_cast<uint32_t>(request.Size.y);

		if (request.Mode == SceneMode::Play) {
			UseGameCamera(view, scene, camera);
			view.DrawGrid = false;
		}
		else {
			UseEditorCamera(view, camera);
			if (camera.IsOrthographic()) view.FocusDistance = glm::length(camera.GetFocalPoint() - camera.GetPosition());
			view.Wireframe = WireframeMode(request.Shading);
			if (request.PickRect) view.PickRect = *request.PickRect;
			if (request.Overlays) CollectOutlined(view, scene, selection);
			else view.DrawGrid = false;
			// Weight Paint: the active group's weights as colors on the painted model
			const WeightPaintSession& weights = WeightPaintSession::Get();
			if (weights.IsActive()) {
				view.WeightEntity = static_cast<int>(static_cast<uint32_t>(weights.GetEntity()));
				view.WeightBone = weights.ActiveBone();
				view.WeightZeroBlack = weights.ShowZeroBlack;
				view.WeightValues = weights.StaticValues();
			}
		}

		if (request.Mouse) {
			view.PickX = request.Mouse->x;
			view.PickY = request.Mouse->y;
		}
		return view;
	}

}
