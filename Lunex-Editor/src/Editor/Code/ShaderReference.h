#pragma once

/**
 * @file ShaderReference.h
 * @brief What the shaders of the user (.lushader) can use, for the program where they are written: a file to read
 * that goes with the solution, and the colours of the language (a TextMate grammar).
 */

#include <string>

namespace Lunex::ShaderReference {

	std::string Text();
	std::string Grammar();

}
