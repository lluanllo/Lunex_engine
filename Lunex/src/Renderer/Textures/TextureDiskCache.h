#pragma once

/**
 * @file TextureDiskCache.h
 * @brief Compressed textures kept on disk, so an image file is compressed once and not every
 * time it is loaded. One file per source image, named after its path from the project folder (the
 * directory is <project>/Cache/Textures), so a moved project and an exported game keep their entries;
 * it is used only while the source keeps the size and modification time it was made from.
 */

#include "BlockCompression.h"

#include <filesystem>

namespace Lunex::TextureDiskCache {

	// False when there is no valid entry for `source` in `directory`
	// `color`: the sRGB encoding of the file (a separate entry from its data encoding)
	bool Read(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, BlockCompression::Image& out);
	// The entry that Read would use, by its header alone; empty when there is none
	std::filesystem::path Find(const std::filesystem::path& directory, const std::filesystem::path& source, bool color);
	void Write(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, const BlockCompression::Image& image);

}
