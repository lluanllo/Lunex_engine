#pragma once

/**
 * @file AssetIdentity.h
 * @brief The ID some asset files store (materials, mesh assets, prefabs, animations, rigs...).
 * A copy of such a file must not keep the ID of its original.
 */

#include <cstddef>
#include <filesystem>

namespace Lunex {

	// Gives the file, or every asset file under a folder, a new ID. Returns how many changed
	size_t GiveNewAssetIDs(const std::filesystem::path& path);

}
