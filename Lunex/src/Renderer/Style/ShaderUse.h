#pragma once

/**
 * @file ShaderUse.h
 * @brief A shader of the user (.lushader) where it is used, with the values that are not those of its file.
 */

#include <glm/glm.hpp>

#include <map>
#include <string>

namespace Lunex {

	struct ShaderUse {
		std::string Shader;                          // path, in the assets
		bool Enabled = true;
		std::map<std::string, glm::vec4> Values;     // of its uniforms, by name
		std::map<std::string, std::string> Textures; // path of each
	};

}
