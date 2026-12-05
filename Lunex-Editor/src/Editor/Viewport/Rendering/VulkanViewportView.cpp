#include "stpch.h"
#include "VulkanViewportView.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Camera/EditorCamera.h"
#include "Editor/Selection/EntitySelection.h"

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
			const glm::mat4 world = scene.GetWorldTransform(camera);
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
				default:                                 return 0;
			}
		}

		// Selected entities and their children: a selected parent outlines its whole hierarchy
		void CollectOutlined(VulkanRenderView& view, Scene& scene, const EntitySelection& selection) {
			std::vector<Entity> pending(selection.GetAll().begin(), selection.GetAll().end());
			while (!pending.empty() && view.Selected.size() < kMaxOutlined) {
				Entity entity = pending.back();
				pending.pop_back();
				if (!entity) continue;
				view.Selected.push_back(static_cast<int>(static_cast<uint32_t>(entity)));
				for (Entity child : scene.GetChildren(entity)) pending.push_back(child);
			}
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
			CollectOutlined(view, scene, selection);
		}

		if (request.Mouse) {
			view.PickX = request.Mouse->x;
			view.PickY = request.Mouse->y;
		}
		return view;
	}

}
