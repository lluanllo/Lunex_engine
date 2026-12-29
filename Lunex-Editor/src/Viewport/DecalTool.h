#pragma once

/**
 * @file DecalTool.h
 * @brief Decals placed by hand in the viewport. A pin at the middle of the selected one slides over what is seen and turns
 * it to each surface; the one at its corner makes it larger and turns it around (Ctrl: every 15 degrees). One just
 * created follows the mouse until a click leaves it there. The dots of the others select them.
 */

#include "Scene/Entity.h"
#include "ViewportProjection.h"

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class EntitySelection;

	class DecalTool {
	public:
		// Every frame inside the viewport window. `input`: the mouse is free and over the image
		void Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool input);
		void Cancel();
		// Escape, Enter: it stays where it is. True when it was going with the mouse
		bool OnFinish() { const bool was = m_Placing; m_Placing = false; return was; }

		// The next decal selected goes with the mouse until a click (one just created)
		static void PlaceNext() { s_PlaceNext = true; }

		bool IsDragging() const { return m_Drag != Handle::None || m_Placing; }
		// Its pin is where the gizmo is: with the mouse on it, the gizmo steps aside
		bool HidesGizmo() const { return m_OverPin || IsDragging(); }
		// The mouse is over a handle, or a click would leave the decal there
		bool IsOver() const { return m_Over; }

	private:
		enum class Handle { None = 0, Middle, Corner };

		Entity m_Entity;
		Handle m_Drag = Handle::None;
		bool m_Placing = false, m_Over = false, m_OverPin = false;
		glm::vec2 m_Grab{ 0.0f };        // from the mouse to the pin, in pixels
		static inline bool s_PlaceNext = false;
	};

}
