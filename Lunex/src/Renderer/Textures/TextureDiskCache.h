#pragma once

/**
 * @file TextureDiskCache.h
 * @brief Compressed textures kept on disk, so an image file is compressed once and not every
 * time it is loaded. One file per source image, named after its path from the project folder (the
 * directory is <project>/Cache/Textures), so a moved project and an exported game keep their entries;
 * it is used only while the source keeps the size and modification time it was made from.
 *
 * An exported game does not carry the image next to its entry: in its place goes a stand-in, a file of
 * a few bytes with the name, the write time and (inside) the size of the image. Whoever only asks if the file
 * is there needs nothing else; whoever wants its pixels takes them from the entry.
 */

#include "BlockCompression.h"

#include <filesystem>

namespace Lunex::TextureDiskCache {

	// False when there is no valid entry for `source` in `directory`
	// `color`: the sRGB encoding of the file (a separate entry from its data encoding)
	bool Read(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, BlockCompression::Image& out);
	// The entry that Read would use, by its header alone; empty when there is none
	std::filesystem::path Find(const std::filesystem::path& directory, const std::filesystem::path& source, bool color);
	// What a stand-in of `source` holds; empty when the file cannot be read
	std::string StandInFor(const std::filesystem::path& source);
	bool IsStandIn(const std::filesystem::path& source);
	void Write(const std::filesystem::path& directory, const std::filesystem::path& source, bool color, const BlockCompression::Image& image);

}
