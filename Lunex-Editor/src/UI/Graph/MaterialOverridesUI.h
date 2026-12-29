#pragma once

/**
 * @file MaterialOverridesUI.h
 * @brief What one object changes of its material, without a copy of it: the named Value and RGB nodes
 * and the sockets of the surface. The rest keeps following the material.
 */

namespace Lunex { class MaterialInstance; }

namespace Lunex::UI {

	// True when a value changed
	bool DrawMaterialOverrides(MaterialInstance& instance);

}
