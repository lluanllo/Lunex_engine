#include "stpch.h"
#include "OpenGLWireframe.h"

#include "Editor/Selection/SelectionHierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/DrawnMesh.h"
#include "Scene/Camera/EditorCamera.h"
#include "Renderer/Wireframe/WireframeRenderer.h"

#include <unordered_set>

namespace Lunex::OpenGLWireframe {

	namespace {
		constexpr size_t kMaxHighlighted = 4096;   // same limit as the Vulkan outline

		std::vector<WireframeDraw> GatherMeshes(Scene& scene, const EntitySelection& selection) {
			std::unordered_set<entt::entity> highlighted;
			for (Entity entity : SelectedWithDescendants(scene, selection, kMaxHighlighted)) highlighted.insert(entity);

			std::vector<WireframeDraw> draws;
			auto view = scene.GetAllEntitiesWith<TransformComponent, MeshComponent>();
			for (const entt::entity id : view) {
				const MeshComponent& mesh = view.get<MeshComponent>(id);
				if (!mesh.MeshModel || scene.IsHidden(id)) continue;
				Entity entity{ id, &scene };
				WireframeDraw draw;
				const DrawnMesh drawn = DrawnMeshOf(scene, entity);
				draw.Mesh = drawn.Shown;
				draw.Transform = drawn.World;
				draw.Bones = drawn.Palette;
				draw.Selected = highlighted.count(id) != 0;
				draws.push_back(draw);
			}
			return draws;
		}
	}

	void Draw(Scene& scene, const EditorCamera& camera, const EntitySelection& selection, ViewportShading shading) {
		if (shading == ViewportShading::Rendered || shading == ViewportShading::TriangleGroups) return;
		const WireframeStyle style = shading == ViewportShading::Wireframe ? WireframeStyle::XRay : WireframeStyle::Overlay;
		WireframeRenderer::Render(GatherMeshes(scene, selection), camera.GetViewProjection(), style);
	}

}
