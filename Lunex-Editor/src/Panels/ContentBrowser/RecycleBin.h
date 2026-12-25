#pragma once

/**
 * @file RecycleBin.h
 * @brief Deleting that can be taken back: the Windows recycle bin, the freedesktop trash on Linux.
 */

#include <filesystem>
#include <string>

namespace Lunex::RecycleBin {

	// Moves a file or folder there, without any dialog of the system. False: it stays where it
	// was (`error` says why); it is never deleted for good instead
	bool Move(const std::filesystem::path& path, std::string& error);

}
