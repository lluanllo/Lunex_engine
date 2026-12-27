#pragma once

/**
 * @file CableTool.h
 * @brief Cables placed by hand in the viewport. One just created takes two clicks: where it begins and where it ends; each
 * end is tied to the object it is left on. Afterwards a pin at each end moves it to another place or object (Ctrl: it is
 * not tied to anything), and the one at its middle, pulled down, gives it more rope.
 */

#include "Scene/Entity.h"
#include "ViewportProjection.h"

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class EntitySelection;

	class CableTool {
	public:
		// Every frame inside the viewport window. `input`: the mouse is free and over the image
		void Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool input);
		void Cancel();
		// Escape, Enter: it stays as it is. True when it was going with the mouse
		bool OnFinish() { const bool was = m_Placing > 0; m_Placing = 0; return was; }

		// The next cable selected is placed with clicks (one just created)
		static void PlaceNext() { s_PlaceNext = true; }

		bool IsDragging() const { return m_Drag != Handle::None || m_Placing > 0; }
		// The mouse is over a pin, or a click would place an end
		bool IsOver() const { return m_Over; }

	private:
		enum class Handle { None = 0, From, To, Middle };

		// Leaves an end where the pixel is
		void Leave(Scene& scene, const ViewportProjection& projection, const glm::vec2& pixel, bool end, bool tie);

		Entity m_Entity;
		Handle m_Drag = Handle::None;
		int m_Placing = 0;               // ends to place: 2, 1, 0
		bool m_Over = false;
		glm::vec2 m_Grab{ 0.0f };        // from the mouse to the pin, in pixels
		static inline bool s_PlaceNext = false;
	};

}
