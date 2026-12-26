#pragma once

/**
 * @file WireframeRenderer.h
 * @brief OpenGL wireframe view: the triangles of the meshes it is given, drawn as lines into the
 * bound framebuffer (color attachment 0 only, entity IDs are kept for picking).
 *
 * The Vulkan renderer draws its own (VulkanRenderView::Wireframe); the caller decides what to draw.
 */

#include <glm/glm.hpp>
#include <vector>

namespace Lunex {

	class Model;

	struct WireframeDraw {
		const Model* Mesh = nullptr;
		glm::mat4 Transform{ 1.0f };
		const std::vector<glm::mat4>* Bones = nullptr;   // skinning palette (skinned models)
		bool Selected = false;
	};

	enum class WireframeStyle {
		Overlay,   // dark wires over the image, hidden behind surfaces
		XRay,      // only the wires, light on a dark background, all of them seen
	};

	namespace WireframeRenderer {

		void Render(const std::vector<WireframeDraw>& draws, const glm::mat4& viewProjection, WireframeStyle style);

		// Frees the program and buffer (they are made on first use)
		void Shutdown();

	}

}
