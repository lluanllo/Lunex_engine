#pragma once

/**
 * @file ArmatureEditTool.h
 * @brief Edit Armature mode (Blender's armature Edit Mode) on an Armature component: the bones
 * drawn with their joints; click a joint (head or tail) to pick it and drag it in the plane
 * facing the view. Bones joined at that point follow; with X-Axis Mirror the other side's joint
 * moves too. A drag is one undo step.
 *
 * Roll: the active bone shows its X (red) and Z (blue) axes; drag the dot at the end of Z around
 * the bone, or press Ctrl+R and move the mouse (click keeps it, Esc or right click gives it up).
 * Shift+N opens Recalculate Roll (Z toward up, front or the view).
 */

#include "ViewportProjection.h"

#include "Scene/Entity.h"

#include <glm/glm.hpp>

namespace Lunex {

	class ArmatureEditTool {
	public:
		void Update(Entity entity, const ViewportProjection& projection, bool canStart);
		bool IsDragging() const { return m_Dragging || m_Rolling; }
		void Cancel() { m_Dragging = m_Rolling = false; }

		static bool& MirrorX() { static bool mirror = true; return mirror; }

	private:
		bool m_Dragging = false;
		bool m_Rolling = false, m_RollByKey = false;
		float m_RollStart = 0.0f, m_RollMirrorStart = 0.0f;
		float m_RollMouse = 0.0f;         // Ctrl+R: mouse angle around the bone when it began
		int m_Bone = -1;
		bool m_Tail = false;
		glm::vec3 m_Start{ 0.0f };       // the joint where the drag began (model space)
		glm::vec2 m_Grab{ 0.0f };        // the mouse offset from the joint on the screen
	};

}
