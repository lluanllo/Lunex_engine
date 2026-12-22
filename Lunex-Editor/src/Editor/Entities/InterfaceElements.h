#pragma once

/**
 * @file InterfaceElements.h
 * @brief The elements of the game interface that can be added (and ready-made groups of them),
 * shared by the Add menu and the UI editor.
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <vector>

namespace Lunex {

	class Scene;
	class EntityOperations;

	class InterfaceElements {
	public:
		struct Kind {
			const char* Name;
			const char* Description;
			bool Template;      // a group of elements
			glm::vec2 Size;
		};
		static const std::vector<Kind>& Kinds();

		// A new element inside `parent` (an element, a canvas or nothing)
		static Entity Create(Scene& scene, EntityOperations& operations, size_t kind, Entity parent);

		// Items of an open menu. `active`: the new element goes in it when it belongs to the interface
		static Entity Menu(Scene& scene, EntityOperations& operations, Entity active);

		static bool IsInterface(Entity entity);
		static const char* TypeName(Entity entity);
	};

}
