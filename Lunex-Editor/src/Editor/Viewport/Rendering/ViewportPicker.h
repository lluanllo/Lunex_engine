#pragma once

/**
 * @file ViewportPicker.h
 * @brief Which entities are under the mouse or inside a box selection in the viewport.
 * Vulkan: the IDs the scene renderer copied back with its frame (see VulkanRenderView PickX /
 * PickRect). OpenGL: the entity ID attachments (G-Buffer for meshes, the viewport framebuffer
 * for sprites and icons).
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <optional>
#include <vector>

namespace Lunex {

	class Scene;
	class Framebuffer;

	namespace ViewportPicker {

		// Pixel under the mouse in a viewport with these screen bounds (bottom-left origin, like
		// the framebuffers); none when the mouse is outside
		std::optional<glm::ivec2> MousePixel(const glm::vec2& boundsMin, const glm::vec2& boundsMax);

		Entity HoveredEntity(Scene& scene, Framebuffer& target, const std::optional<glm::ivec2>& mouse);

		// Entity IDs of a box selection, sorted, unique. OpenGL reads glRequest now; Vulkan
		// returns false until the rectangle it was given arrives (a frame or two later)
		bool BoxEntities(Framebuffer& target, const std::optional<glm::ivec4>& glRequest, std::vector<int>& ids);

	}

}
