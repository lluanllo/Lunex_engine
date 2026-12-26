#pragma once

/**
 * @file JointTool.h
 * @brief The joint of the selected entity, edited in the viewport: its anchor, what it turns about or moves along, and
 * how far. The anchor goes to the corners, edges and middles of the object when it is near them, the axis to those of
 * the object and of the world (Ctrl: free).
 */

#include "Scene/Entity.h"
#include "ViewportProjection.h"

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class EntitySelection;

	class JointTool {
	public:
		// Every frame inside the viewport window. `input`: the mouse is free and over the image
		void Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool input);
		void Cancel();

		bool IsDragging() const { return m_Drag != Handle::None; }
		// The mouse is over a handle
		bool IsOver() const { return m_Over; }

	private:
		enum class Handle { None = 0, Anchor, Axis, Lower, Upper };

		Entity m_Entity;
		Handle m_Drag = Handle::None;
		glm::vec2 m_Grab{ 0.0f };        // from the mouse to the handle, in pixels
		bool m_Over = false;
	};

}
