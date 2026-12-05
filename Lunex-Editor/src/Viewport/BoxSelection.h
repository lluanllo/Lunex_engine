#pragma once

/**
 * @file BoxSelection.h
 * @brief Drag a rectangle over the viewport to select what is drawn inside it
 *
 * Shift adds to the selection, Ctrl removes from it, otherwise it replaces it. What is inside is
 * read from the entity ID image of the renderer (only visible entities, like Blender's solid
 * mode), so the request is resolved by whoever drives the renderer, maybe a frame later.
 */

#include "ViewportProjection.h"

#include <glm/glm.hpp>

#include <optional>
#include <vector>

namespace Lunex {

	class Scene;
	class EntitySelection;

	class BoxSelection {
	public:
		enum class Mode { Replace, Add, Subtract };

		// Every frame inside the viewport window. `canStart`: a left press here may begin a box
		void Update(const ViewportRect& viewport, bool canStart);
		bool IsDragging() const { return m_Dragging; }

		// Rectangle to read (x, y, width, height in pixels of the image, origin bottom-left)
		std::optional<glm::ivec4> TakeRequest();
		// Entity IDs found in the requested rectangle: changes the selection
		void Resolve(EntitySelection& selection, Scene& scene, const std::vector<int>& entityIDs);
		bool IsWaiting() const { return m_Waiting; }

	private:
		bool m_Pressed = false, m_Dragging = false, m_Waiting = false;
		glm::vec2 m_Start{ 0.0f };
		Mode m_Mode = Mode::Replace;
		std::optional<glm::ivec4> m_Request;
	};

}
