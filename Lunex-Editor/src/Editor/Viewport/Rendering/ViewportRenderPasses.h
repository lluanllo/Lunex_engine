#pragma once

/**
 * @file ViewportRenderPasses.h
 * @brief The frame of the editor viewport around the scene update: clearing the viewport
 * framebuffer, the passes that follow the scene geometry (OpenGL deferred: lighting, sky and
 * sprites, post-processing, editor icons; Vulkan: the 2D batches its renderer draws) and the
 * counters of the main view for the frame profiler.
 *
 * Order of a frame: BeginFrame -> Scene update (geometry) -> AfterSceneUpdate -> the Vulkan
 * scene render (if Vulkan) -> ReportCounters.
 */

#include "Core/Core.h"
#include "Scene/Core/SceneMode.h"
#include "Viewport/ViewportSettings.h"

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class Framebuffer;
	class EditorCamera;
	class EntitySelection;

	namespace ViewportRenderPasses {

		// Resets the renderer stats, binds and clears the viewport framebuffer (entity IDs to -1)
		// and drops the Vulkan 2D batches of the previous frame
		void BeginFrame(Framebuffer& target, const glm::vec2& size);

		// What follows the geometry, seen from the editor camera (Edit / Simulate) or the game
		// camera (Play, without editor icons nor wireframe). OpenGL draws the wireframe shading
		// modes here (Vulkan: VulkanRenderView::Wireframe)
		void AfterSceneUpdate(Scene& scene, SceneMode mode, EditorCamera& camera, const Ref<Framebuffer>& target,
			ViewportShading shading, const EntitySelection& selection);

		// Draw calls, meshes and triangles of the main view: call before any preview renders,
		// they reset the same stats
		void ReportCounters();

	}

}
