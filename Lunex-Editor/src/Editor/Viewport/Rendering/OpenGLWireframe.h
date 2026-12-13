#pragma once

/**
 * @file OpenGLWireframe.h
 * @brief The wireframe shading modes of the viewport on OpenGL: gathers the meshes of the scene
 * (selected ones and their children highlighted) for WireframeRenderer. Vulkan draws them from
 * VulkanRenderView::Wireframe.
 */

#include "Viewport/ViewportSettings.h"

namespace Lunex {

	class Scene;
	class EditorCamera;
	class EntitySelection;

	namespace OpenGLWireframe {

		// Into the bound framebuffer, after post-processing and before the grid and editor icons.
		// Does nothing in Rendered mode
		void Draw(Scene& scene, const EditorCamera& camera, const EntitySelection& selection, ViewportShading shading);

	}

}
