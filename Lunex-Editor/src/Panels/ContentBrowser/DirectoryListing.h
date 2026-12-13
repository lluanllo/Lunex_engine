#pragma once

/**
 * @file DirectoryListing.h
 * @brief What the browser shows of the disk, read again now and then instead of every frame:
 *  - the entries of the open folder, sorted (folders first, then by name) with their size or
 *    item count, read when the folder changes and twice a second;
 *  - the folders inside each folder of the folder tree, read once a second while shown.
 */

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Lunex {

	struct DirectoryEntry {
		std::filesystem::path Path;
		bool IsDirectory = false;
		uintmax_t Size = 0;       // bytes (files)
		size_t ChildCount = 0;    // entries (folders)
	};

	struct FolderEntry {
		std::filesystem::path Path;
		bool HasFolders = false;
	};

	class DirectoryListing {
	public:
		// Reads `directory` when it is not the one listed or the listing is older than the interval
		const std::vector<DirectoryEntry>& Get(const std::filesystem::path& directory, double now);
		// The folders inside `directory`, sorted by name. The list stays valid until this is asked
		// again for the same directory
		const std::vector<FolderEntry>& Folders(const std::filesystem::path& directory, double now);
		// The disk changed: everything is read again when next asked for
		void Invalidate() { m_Directory.clear(); m_Generation++; }

		// "12 KB", "3.4 MB"
		static std::string FormatSize(uintmax_t bytes);

	private:
		void Read(const std::filesystem::path& directory);

		struct FolderList {
			std::vector<FolderEntry> Folders;
			double ReadTime = -1.0;
			uint64_t Generation = 0;
		};

		std::filesystem::path m_Directory;
		std::vector<DirectoryEntry> m_Entries;
		double m_ReadTime = -1.0;
		std::map<std::filesystem::path, FolderList> m_Folders;
		uint64_t m_Generation = 1;
	};

}
