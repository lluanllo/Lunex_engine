#pragma once

/**
 * @file CameraPreviewRenderer.h
 * @brief The small "what this camera sees" picture of the viewport, drawn when a camera is
 * selected. Vulkan draws it as the second view of the scene renderer; OpenGL renders it
 * forward into its own framebuffer and restores the state of the main view after.
 */

#include "Core/Core.h"

namespace Lunex {

	class Scene;
	class Entity;
	class Framebuffer;
	class EditorCamera;

	class CameraPreviewRenderer {
	public:
		void Init();   // after the renderer is up
		void Render(Scene& scene, Entity camera, const EditorCamera& editorCamera);

		const Ref<Framebuffer>& GetFramebuffer() const { return m_Framebuffer; }

		static constexpr uint32_t VulkanViewID = 1;

	private:
		void RenderOpenGL(Scene& scene, Entity camera, const EditorCamera& editorCamera, uint32_t width, uint32_t height);

		Ref<Framebuffer> m_Framebuffer;
	};

}
