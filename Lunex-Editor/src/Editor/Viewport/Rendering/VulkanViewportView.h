#pragma once

/**
 * @file VulkanViewportView.h
 * @brief What the Vulkan scene renderer draws for the editor viewport this frame: the camera
 * (editor camera, or the game camera while playing), shading mode, selection outlines and the
 * pixel / rectangle to read entity IDs from.
 */

#include "Scene/Core/SceneMode.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Viewport/ViewportSettings.h"

#include <glm/glm.hpp>

#include <optional>

namespace Lunex {

	class Scene;
	class EditorCamera;
	class EntitySelection;

	struct ViewportViewRequest {
		SceneMode Mode = SceneMode::Edit;
		glm::vec2 Size{ 0.0f };
		ViewportShading Shading = ViewportShading::Rendered;
		bool Overlays = true;                 // grid and selection outlines
		std::optional<glm::ivec2> Mouse;      // pixel under the mouse (bottom-left origin)
		std::optional<glm::ivec4> PickRect;   // box selection to read back (editing only)
	};

	VulkanRenderView BuildVulkanViewportView(Scene& scene, const EditorCamera& camera, const EntitySelection& selection,
		const ViewportViewRequest& request);

}
