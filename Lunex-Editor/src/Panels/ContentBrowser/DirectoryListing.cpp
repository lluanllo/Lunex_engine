#include "stpch.h"
#include "DirectoryListing.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace Lunex {

	namespace {
		constexpr double kInterval = 0.5;         // seconds
		constexpr double kFolderInterval = 1.0;

		std::string Lower(std::string text) {
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		bool HasFolders(const std::filesystem::path& directory) {
			std::error_code error;
			for (auto it = std::filesystem::directory_iterator(directory, error); !error && it != std::filesystem::directory_iterator(); it.increment(error))
				if (it->is_directory(error)) return true;
			return false;
		}
	}

	const std::vector<DirectoryEntry>& DirectoryListing::Get(const std::filesystem::path& directory, double now) {
		if (directory != m_Directory || now - m_ReadTime > kInterval) {
			Read(directory);
			m_Directory = directory;
			m_ReadTime = now;
		}
		return m_Entries;
	}

	const std::vector<FolderEntry>& DirectoryListing::Folders(const std::filesystem::path& directory, double now) {
		FolderList& list = m_Folders[directory];
		if (list.Generation == m_Generation && now - list.ReadTime <= kFolderInterval) return list.Folders;
		list.Folders.clear();
		list.ReadTime = now;
		list.Generation = m_Generation;
		std::error_code error;
		for (auto it = std::filesystem::directory_iterator(directory, error); !error && it != std::filesystem::directory_iterator(); it.increment(error))
			if (it->is_directory(error)) list.Folders.push_back({ it->path(), HasFolders(it->path()) });
		std::sort(list.Folders.begin(), list.Folders.end(), [](const FolderEntry& a, const FolderEntry& b) {
			return Lower(a.Path.filename().string()) < Lower(b.Path.filename().string());
		});
		return list.Folders;
	}

	void DirectoryListing::Read(const std::filesystem::path& directory) {
		m_Entries.clear();
		std::error_code error;
		for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
			DirectoryEntry item;
			item.Path = entry.path();
			item.IsDirectory = entry.is_directory(error);
			if (item.IsDirectory) {
				for (auto it = std::filesystem::directory_iterator(item.Path, error); !error && it != std::filesystem::directory_iterator(); it.increment(error))
					item.ChildCount++;
			}
			else {
				item.Size = entry.file_size(error);
			}
			m_Entries.push_back(std::move(item));
		}
		std::sort(m_Entries.begin(), m_Entries.end(), [](const DirectoryEntry& a, const DirectoryEntry& b) {
			if (a.IsDirectory != b.IsDirectory) return a.IsDirectory;
			return Lower(a.Path.filename().string()) < Lower(b.Path.filename().string());
		});
	}

	std::string DirectoryListing::FormatSize(uintmax_t bytes) {
		const char* units[] = { "B", "KB", "MB", "GB" };
		double value = static_cast<double>(bytes);
		int unit = 0;
		while (value >= 1024.0 && unit < 3) { value /= 1024.0; unit++; }
		char text[32];
		if (unit == 0) std::snprintf(text, sizeof(text), "%llu B", static_cast<unsigned long long>(bytes));
		else std::snprintf(text, sizeof(text), value < 10.0 ? "%.1f %s" : "%.0f %s", value, units[unit]);
		return text;
	}

}
