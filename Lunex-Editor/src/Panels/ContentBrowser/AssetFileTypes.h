#pragma once

/**
 * @file AssetFileTypes.h
 * @brief What a file of the asset folder is, from its extension: the label on its card,
 * the name shown (engine assets hide their extension) and the families used by the browser.
 */

#include <filesystem>
#include <string>

namespace Lunex::AssetFileTypes {

	// Lowercase extension with the dot (".png")
	std::string Extension(const std::filesystem::path& path);

	// "MATERIAL", "MESH", "TEXTURE", ... ("FOLDER" for a directory)
	std::string TypeLabel(const std::filesystem::path& path);

	// File name, without the extension for engine assets (.lumat, .lumesh, ...)
	std::string DisplayName(const std::filesystem::path& path);

	bool IsImage(const std::string& extension);        // png, jpg, bmp, tga
	bool IsHDR(const std::string& extension);          // hdr, hdri
	bool IsSourceCode(const std::string& extension);   // cpp, h, hpp, c

}
