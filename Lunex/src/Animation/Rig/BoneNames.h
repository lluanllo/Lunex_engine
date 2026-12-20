#pragma once

#include <string>

namespace Lunex::Anim {

	// The bone of the other side by its name: Left/Right, .L/.R, _L/_R, L_/R_ (and lower case).
	// Returns the name itself when it has no side (spine, head...)
	std::string MirrorBoneName(const std::string& name);

}
