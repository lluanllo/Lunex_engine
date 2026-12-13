#pragma once

/**
 * @file TextureDiskCache.h
 * @brief Compressed textures kept on disk, so an image file is compressed once and not every
 * time it is loaded. One file per source image, named after its path; it is used only while
 * the source keeps the size and modification time it was made from.
 */

#include "BlockCompression.h"

#include <filesystem>

namespace Lunex::TextureDiskCache {

	// False when there is no valid entry for `source` in `directory`
	// `color`: the sRGB encoding of the file (a separate entry from its data encoding)
	bool Read(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, BlockCompression::Image& out);
	void Write(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, const BlockCompression::Image& image);

}
