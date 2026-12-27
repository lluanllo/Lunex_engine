#pragma once

/**
 * @file ViewportContextMenu.h
 * @brief Right click in the viewport: on an entity, what can be done with the selection; on empty
 *        space, the "Add" menu (the new entity goes where the mouse points)
 */

#include "Core/Core.h"
#include "Scene/Entity.h"
#include "ViewportProjection.h"

#include <glm/glm.hpp>

namespace Lunex {

	class Scene;
	class EntitySelection;
	class EntityOperations;

	// Things the menu asks the viewport / editor to do (they are not entity operations)
	enum class ViewportCommand { None, Move, Rotate, Scale, Focus };

	class ViewportContextMenu {
	public:
		// Opens the menu for the entity under the mouse (null: empty space)
		void Open(Entity hovered, EntitySelection& selection, const ViewportProjection& projection, Scene* scene);
		// Every frame inside the viewport window
		ViewportCommand Draw(const Ref<Scene>& scene, EntitySelection& selection, EntityOperations& operations);
		// Open during the last frame (safe to ask outside ImGui windows, e.g. from input events)
		bool IsOpen() const { return m_Open; }

	private:
		ViewportCommand DrawEntityMenu(EntitySelection& selection, EntityOperations& operations);

		bool m_OnEntity = false;
		bool m_Open = false;
		bool m_CreateHere = false;
		glm::vec3 m_PlaceAt{ 0.0f };
		std::optional<glm::vec3> m_PlaceFacing;   // the normal there, when it is on something
	};

}
