#pragma once

/**
 * @file StyleSource.h
 * @brief Puts the code of a shader of the user into the shaders of the renderers, at the line that says @LNX_STYLE@
 * (assets/shaders: raster/lib/shading.glsl, opengl/lib/direct_lighting.glsl, .../style/post).
 */

#include "Renderer/Style/ShaderCode.h"

#include <string>
#include <vector>

namespace Lunex::StyleSource {

	enum class Api { Vulkan, OpenGL };

	// `source` with it in; false when it has no such line
	bool Insert(std::string& source, const ShaderCode& code, Api api);

	// Errors on the lines of the user, none when it works. Compiles what the Vulkan renderer draws with, whichever API
	// runs (it stays in the cache of SPIR-V). From any thread
	std::vector<ShaderMessage> Compile(const ShaderCode& code);

}
