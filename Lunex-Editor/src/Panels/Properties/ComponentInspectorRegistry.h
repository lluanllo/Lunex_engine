#pragma once

/**
 * @file ComponentInspectorRegistry.h
 * @brief Every component the Properties panel knows: its name in the Add menu, its category,
 * how to test / add it on an entity, and its inspector. The panel draws the cards and the
 * Add menu in this order. A new component = its inspector file + one line in the registry.
 */

#include "Inspectors.h"
#include "UI/Components/ComponentDrawer.h"

#include <string>
#include <vector>

namespace Lunex {

	struct ComponentInspector {
		std::string Name;                                  // Add menu entry
		std::string Help;                                  // what it is for, in that menu
		UI::ComponentCategory Category = UI::ComponentCategory::All;
		bool (*Has)(Entity) = nullptr;
		void (*Add)(Entity) = nullptr;                     // nullptr: not in the Add menu (Transform, Material)
		void (*Draw)(Entity, InspectorContext&) = nullptr;
	};

	const std::vector<ComponentInspector>& GetComponentInspectors();

}
