#pragma once

/**
 * @file EntityCreateMenu.h
 * @brief What an entity can be created as (shapes, lights, effects, UI, audio...), in the picker shared
 *        by the hierarchy and the viewport (Shift+A)
 *
 * Draws it inside a popup opened with UI::PickerMenu::Begin. The created entity is selected; with a
 * placement point it is put there (the viewport puts it where the mouse points).
 */

#include "Core/Core.h"
#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <optional>

namespace Lunex {

	class Scene;
	class EntitySelection;
	class EntityOperations;

	class EntityCreateMenu {
	public:
		// Returns the entity created this frame (null when nothing was picked). `facing`: the normal of what is at `placeAt`
		static Entity Draw(Scene& scene, EntitySelection& selection, EntityOperations& operations,
			std::optional<glm::vec3> placeAt = std::nullopt, std::optional<glm::vec3> facing = std::nullopt);
	};

}
