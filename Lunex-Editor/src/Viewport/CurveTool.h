#pragma once

/**
 * @file CurveTool.h
 * @brief Editing of a curve and of the route along it in the viewport, while the entity that has it (or the
 * one that walks along it) is selected:
 *
 *   drag a point            over the floor under the mouse (Shift: up and down); click it for the move gizmo
 *   click the line          a new point there, already being dragged
 *   Draw (button, or a new curve)   each click on the floor adds a point; Enter, Escape or a right click ends
 *   Delete, X               the selected point
 *   right click             on a point or on the line: what can be done there (stops of the route too)
 *   drag a stop             along the curve
 *   Preview (button)        ghosts walk it as they will while playing
 *
 * Who walks along the curve and stands at its start stays there when the start moves.
 */

#include "Gameplay/RouteFollower.h"
#include "Scene/Entity.h"
#include "ViewportProjection.h"
#include "ViewportSettings.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <unordered_map>

namespace Lunex {

	class Scene;
	class EntitySelection;
	namespace Math { class Spline; }

	class CurveTool {
	public:
		// Every frame inside the viewport window. `input`: the mouse is free and over the image
		void Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, const SnapSettings& snap, bool input);
		void Cancel();

		// The next curve selected is to be drawn at once (one just created)
		static void DrawNext() { s_DrawNext = true; }

		bool IsDragging() const { return m_Drag != Part::None; }
		bool IsDrawing() const { return m_Drawing; }
		// The mouse is over a handle, the line or the bar, or a click would add a point
		bool IsOver() const { return m_Over; }
		// A point is selected: the gizmo moves it, not the entity
		bool HasPoint() const { return m_Point >= 0; }
		// True when it took the key (Delete, X, Enter, Escape)
		bool OnDelete();
		bool OnFinish();

	private:
		enum class Part { None, Point, TangentIn, TangentOut, Stop, Line, Place };
		struct Spot { Part What = Part::None; int Index = -1; float At = 0.0f; };   // At: 0..1 of the curve

		void DrawBar(const ViewportRect& rect, const Math::Spline& curve);
		void DrawWalkers(Scene& scene, const ViewportProjection& projection, const Math::Spline& curve);
		void DrawMenu(const Math::Spline& curve);
		void PointGizmo(const ViewportProjection& projection, const SnapSettings& snap);
		int InsertAt(const Math::Spline& curve, float at);   // the new point
		glm::vec3 ToWorld(const glm::vec3& local) const { return glm::vec3(m_World * glm::vec4(local, 1.0f)); }
		glm::vec3 ToLocal(const glm::vec3& world) const { return glm::vec3(glm::inverse(m_World) * glm::vec4(world, 1.0f)); }

		Entity m_Curve, m_Route;           // m_Route: the selected one that walks along it, or null
		glm::mat4 m_World{ 1.0f };
		Part m_Drag = Part::None;
		int m_Index = -1, m_Point = -1;    // dragged, selected
		Spot m_Menu;
		bool m_Drawing = false, m_Over = false, m_Moved = false, m_GizmoUsed = false;
		glm::vec2 m_Press{ 0.0f };
		struct Walker { Route::State Run; glm::vec3 Start{ 0.0f }; bool Known = false; };
		std::unordered_map<uint32_t, Walker> m_Walkers;   // the ones along this curve
		bool m_Preview = false, m_ToStart = false;
		glm::vec2 m_BarMin{ 0.0f }, m_BarMax{ 0.0f };
		static inline bool s_DrawNext = false;
	};

}
