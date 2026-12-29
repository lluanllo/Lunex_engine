#pragma once

/**
 * @file PhysicsHandTool.h
 * @brief The mouse in the physics of a scene that is being simulated: grab what moves and throw it, hit it, blow it up.
 * With its bar at the bottom of the viewport. What it does is done to the copy that runs: Stop undoes it.
 */

#include "Physics/PhysicsGrab.h"
#include "ViewportProjection.h"

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class EntitySelection;

	class PhysicsHandTool {
	public:
		enum class Tool { Select, Grab, Push, Blast, Cut };

		// Every frame inside the viewport window. `simulating`: the scene runs, seen from the editor's camera; `input`: the
		// mouse is free and over the image
		void Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool simulating, bool paused, bool input);
		void Cancel();

		Tool GetTool() const { return m_Tool; }
		void SetTool(Tool tool);
		bool IsHolding() const { return m_Grab.IsHolding(); }
		// The press of the button is its own, not the start of a box
		bool TakesDrag() const { return m_Grab.IsHolding() || m_WakingFrames > 0 || TakesClicks(); }
		// The mouse is over its bar
		bool IsOver() const { return m_Over; }
		// A click on the image is a blow, not a choice
		bool TakesClicks() const { return m_Running && (m_Tool == Tool::Push || m_Tool == Tool::Blast || m_Tool == Tool::Cut); }
		// The transform gizmo is out of the way of the hand
		bool HidesGizmo() const { return m_Running && m_Tool != Tool::Select; }

	private:
		void DrawBar(const ViewportRect& viewport, bool paused);
		void Hold(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, const ViewportProjection::Ray& ray, bool input);
		void Hit(Scene& scene, const ViewportProjection& projection, const ViewportProjection::Ray& ray, bool input);
		void Tell(const ViewportProjection& projection, const glm::vec3& at, const char* text) const;

		PhysicsGrab m_Grab;
		Tool m_Tool = Tool::Grab;
		bool m_Running = false, m_Over = false;
		float m_Depth = 0.0f;            // of what is held, along the view
		glm::vec3 m_Spin{ 0.0f };
		int m_WakingFrames = 0;          // left to take a character that is going limp
		float m_Blow = 600.0f;           // N s
		float m_Blast = 400.0f, m_Radius = 4.0f;
	};

}
