#pragma once

/**
 * @file EntityIcons.h
 * @brief How an entity is shown in lists and menus: the icon and color of what it is (light,
 * camera, mesh...) and a short name of that kind. The hierarchy and the viewport menu share it.
 */

#include "Scene/Entity.h"
#include "UI/Icons/Icons.h"

namespace Lunex::EntityIcons {

	UI::Icon IconOf(Entity entity);
	ImU32 ColorOf(UI::Icon icon);
	// "Mesh", "Point Light", "Camera"... ("Entity" when it has nothing that tells)
	const char* KindOf(Entity entity);

}
