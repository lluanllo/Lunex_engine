#pragma once

/**
 * @file TextureReference.h
 * @brief Where the image a model file names is on disk. Models write paths in many ways (relative,
 * with backslashes, absolute paths of the author's machine): all are looked for next to the model.
 */

#include <string>

namespace Lunex::TextureReference {

	// The file `reference` names, looked for from `modelDirectory`; empty when it is not there.
	// Embedded images ("*0", "*1"...) are not files: they give empty too
	std::string Find(const std::string& modelDirectory, const std::string& reference);

}
