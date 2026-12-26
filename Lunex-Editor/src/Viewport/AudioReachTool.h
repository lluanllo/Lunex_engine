#pragma once

/**
 * @file AudioReachTool.h
 * @brief How far a sound or a reverb zone reaches, dragged in the viewport while its entity is selected:
 * the handle where it is at full volume and the one where it is no longer heard. A box has one per side.
 *
 * A source that takes its settings from its asset gets its own ones (Override) at the first drag: the asset
 * may be used in other places.
 */

#include "Scene/Entity.h"
#include "ViewportProjection.h"

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class EntitySelection;

	class AudioReachTool {
	public:
		// Every frame inside the viewport window. `input`: the mouse is free and over the image
		void Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool input);
		void Cancel();

		bool IsDragging() const { return m_Drag >= 0; }
		// The mouse is over a handle
		bool IsOver() const { return m_Over; }

	private:
		Entity m_Entity;
		int m_Drag = -1;                 // of a sphere, 0: full volume, 1: the end. Of a box, 0 to 2: its sides, 3: the end
		glm::vec3 m_Axis{ 1.0f, 0.0f, 0.0f };
		float m_Sides[3] = { 1.0f, 1.0f, 1.0f };   // of a box, which of the two faces has the handle
		float m_Grab = 0.0f;             // from the handle to where it was taken, in metres
		bool m_Over = false, m_Placed = false;
	};

}
