#pragma once

/**
 * @file DirectoryListing.h
 * @brief The entries of the open folder, sorted (folders first, then by name) with their size
 * or item count. Read again when the folder changes and twice a second, not every frame.
 */

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	struct DirectoryEntry {
		std::filesystem::path Path;
		bool IsDirectory = false;
		uintmax_t Size = 0;       // bytes (files)
		size_t ChildCount = 0;    // entries (folders)
	};

	class DirectoryListing {
	public:
		// Reads `directory` when it is not the one listed or the listing is older than the interval
		const std::vector<DirectoryEntry>& Get(const std::filesystem::path& directory, double now);
		void Invalidate() { m_Directory.clear(); }

		// "12 KB", "3.4 MB"
		static std::string FormatSize(uintmax_t bytes);

	private:
		void Read(const std::filesystem::path& directory);

		std::filesystem::path m_Directory;
		std::vector<DirectoryEntry> m_Entries;
		double m_ReadTime = -1.0;
	};

}
