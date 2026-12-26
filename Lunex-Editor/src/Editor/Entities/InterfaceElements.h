#pragma once

/**
 * @file InterfaceElements.h
 * @brief The elements of the game interface that can be added (and ready-made groups of them),
 * shared by the Add menu and the UI editor.
 */

#include "Scene/Entity.h"
#include "UI/Controls/PickerMenu.h"

#include <glm/glm.hpp>

#include <functional>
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

		// The ones a menu offers; pick: the index of the chosen one
		static std::vector<UI::PickerItem> Items(const std::function<void(size_t)>& pick);

		static bool IsInterface(Entity entity);
		static const char* TypeName(Entity entity);
	};

}
