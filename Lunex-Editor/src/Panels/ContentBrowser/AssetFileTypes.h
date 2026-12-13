#pragma once

/**
 * @file AssetFileTypes.h
 * @brief What a file of the asset folder is, from its extension: one table gives the label on
 * its card, its icon and its color; also the name shown (engine assets hide their extension)
 * and the families used by the browser.
 */

#include "UI/UICore.h"
#include "UI/Icons/Icons.h"

#include <filesystem>
#include <string>

namespace Lunex::AssetFileTypes {

	struct AssetType {
		const char* Label;   // "MATERIAL", "MESH", ... ("FOLDER", "FILE")
		UI::Icon Icon;
		UI::Color Color;     // one hue per type: card stripe, icon, list dot
	};

	// The type of a file or folder (FILE when the extension is unknown)
	const AssetType& TypeOf(const std::filesystem::path& path);
	const AssetType& FolderType();
	// A folder by what its name says it holds ("Textures", "Materials", "Audio"...): the icon is
	// the emblem on the folder and the color its own; FolderType() when the name says nothing
	const AssetType& FolderTypeOf(const std::filesystem::path& folder);

	// Lowercase extension with the dot (".png")
	std::string Extension(const std::filesystem::path& path);

	// File name, without the extension for engine assets (.lumat, .lumesh, ...)
	std::string DisplayName(const std::filesystem::path& path);

	bool IsImage(const std::string& extension);        // png, jpg, bmp, tga
	bool IsHDR(const std::string& extension);          // hdr, hdri
	bool IsSourceCode(const std::string& extension);   // cpp, h, hpp, c

}
