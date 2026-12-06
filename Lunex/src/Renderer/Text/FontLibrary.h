#pragma once

/**
 * @file FontLibrary.h
 * @brief The fonts in use, each file loaded once (its atlas is built on first use).
 */

#include "Renderer/Text/Font.h"

#include <filesystem>

namespace Lunex::FontLibrary {

	// The font of a file; an empty path, or a file that cannot be read, gives the default font
	Ref<Font> Get(const std::filesystem::path& path);
	// The engine font (Inter Regular); null only when its file is missing too
	Ref<Font> GetDefault();
	// Before the renderer shuts down (the atlases are GPU textures)
	void Clear();

}
