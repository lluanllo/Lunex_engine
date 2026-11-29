#pragma once

/**
 * @file MaterialSurfaceUI.h
 * @brief Blender-like "Surface" panel of a node material (Properties editor)
 *
 * Draws the node tree that feeds the Material Output as a list of sockets: values are edited in
 * place, the colored dot of each socket plugs / removes nodes, linked nodes unfold recursively.
 */

#include "Core/Core.h"
#include "Assets/Materials/MaterialAsset.h"

namespace Lunex::UI {

	// Draws the surface of `material`. Changes are compiled right away. Returns true when something changed.
	bool DrawMaterialSurface(const Ref<MaterialAsset>& material);

}
