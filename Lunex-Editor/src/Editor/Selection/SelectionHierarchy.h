#pragma once

/**
 * @file SelectionHierarchy.h
 * @brief The selected entities with all their descendants: what the viewport highlights (a
 * selected parent highlights its whole hierarchy)
 */

#include "Scene/Entity.h"

#include <vector>

namespace Lunex {

	class Scene;
	class EntitySelection;

	// At most `limit` entities; parents come before their children
	std::vector<Entity> SelectedWithDescendants(Scene& scene, const EntitySelection& selection, size_t limit);

}
