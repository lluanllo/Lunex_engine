#pragma once

/**
 * @file EntitySelection.h
 * @brief The entities selected in the editor (shared by the hierarchy, the viewport and the actions)
 *
 * Blender-like: a set of selected entities plus the active one (the last clicked, drawn lighter;
 * pivots and "Local" orientation follow it). Nothing here knows about panels or input.
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <set>
#include <vector>

namespace Lunex {

	class EntitySelection {
	public:
		const std::set<Entity>& GetAll() const { return m_Entities; }
		bool IsEmpty() const { return m_Entities.empty(); }
		size_t Count() const { return m_Entities.size(); }
		bool Contains(Entity entity) const { return m_Entities.count(entity) != 0; }

		// Active element: last selected (null when the selection is empty)
		Entity GetActive() const { return m_Active; }

		// Only this entity (null clears)
		void Select(Entity entity);
		// Adds and makes it active
		void Add(Entity entity);
		void Remove(Entity entity);
		void Toggle(Entity entity);
		// Already selected: becomes the active one
		void SetActive(Entity entity);
		// Replaces the selection (the last one is active)
		void Set(const std::vector<Entity>& entities);
		void Clear();
		// A click on an entity (null: on nothing). Plain: only it (an entity of a multi-selection
		// becomes the active one); extend (Shift): adds it; toggle (Ctrl): adds or removes it
		void Click(Entity entity, bool extend, bool toggle);

		// Drops entities that no longer exist (deleted, undone...)
		void Validate();

		// Selected entities without a selected ancestor: transforming them moves the rest
		std::vector<Entity> GetTopLevel() const;

		// Pivots (world space)
		glm::vec3 MedianPoint() const;
		glm::vec3 ActivePoint() const;
		glm::vec3 BoundingBoxCenter() const;

	private:
		std::set<Entity> m_Entities;
		Entity m_Active;
	};

}
