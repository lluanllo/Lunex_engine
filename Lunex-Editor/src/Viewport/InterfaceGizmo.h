#pragma once

/**
 * @file InterfaceGizmo.h
 * @brief Editing of interface elements with the mouse: pick, move, resize, anchors, guides.
 *
 * Works on what UISystem::Render drew last, wherever that was: the viewport and the UI editor
 * share it. Elements are moved in a container by changing their order.
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <vector>

struct ImDrawList;

namespace Lunex {

	class Scene;
	class EntitySelection;

	class InterfaceGizmo {
	public:
		struct Options {
			bool Snap = true;          // to the edges and centers of the parent and the siblings
			float Grid = 0.0f;         // units, 0 = off
			bool Anchors = false;      // show them and let them be moved
			bool ClearOnEmpty = false; // a click on nothing deselects
		};

		void Draw(Scene& scene, EntitySelection& selection, ImDrawList* drawList, bool hovered, const Options& options);
		bool IsDragging() const { return m_Part != 0; }
		bool IsOver() const { return m_Over; }       // the mouse would edit, or is editing

		// ---- Also from buttons and fields. Rects are screen pixels (UIElementComponent::Rect)
		static void SetRect(Entity entity, const glm::vec4& rect);
		// Other anchors, same place
		static void SetAnchors(Entity entity, const glm::vec2& min, const glm::vec2& max, const glm::vec2& pivot);
		static void SetAnchorPreset(Entity entity, int preset, bool alsoMove);
		static bool IsInContainer(Scene& scene, Entity entity);
		static void Nudge(Scene& scene, const EntitySelection& selection, const glm::vec2& units);
		enum class Align { Left, CenterX, Right, Top, CenterY, Bottom, SpaceX, SpaceY };
		// One element: in its parent. Several: to the active one (Space: the same gap between them)
		static void AlignSelection(Scene& scene, const EntitySelection& selection, Align how);

	private:
		struct Moved { Entity E; glm::vec4 Rect; };
		void Begin(Scene& scene, EntitySelection& selection, int part, const glm::vec2& mouse);
		void Drag(Scene& scene, ImDrawList* drawList, const glm::vec2& mouse, const Options& options);
		void DragAnchor(const glm::vec2& mouse, bool snap);
		void DragInContainer(Scene& scene, ImDrawList* drawList, const glm::vec2& mouse);

		int m_Part = 0;
		bool m_Over = false, m_Moving = false;
		glm::vec2 m_Start{ 0.0f };
		Entity m_Entity;
		std::vector<Moved> m_Moved;
	};

}
