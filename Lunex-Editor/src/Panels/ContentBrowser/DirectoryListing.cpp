#include "stpch.h"
#include "DirectoryListing.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace Lunex {

	namespace {
		constexpr double kInterval = 0.5;         // seconds
		constexpr double kFolderInterval = 1.0;
		constexpr double kSearchInterval = 2.0;

		std::string Lower(std::string text) {
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		// What the compiler leaves beside the scripts (bin/Release, bin/Debug): not something to work with
		bool IsBuildOutput(const std::filesystem::path& path) {
			if (path.filename() != "bin" && path.filename() != "bin-int") return false;
			std::error_code error;
			return std::filesystem::is_directory(path / "Release", error) || std::filesystem::is_directory(path / "Debug", error);
		}

		DirectoryEntry Describe(const std::filesystem::directory_entry& entry) {
			std::error_code error;
			DirectoryEntry item;
			item.Path = entry.path();
			item.IsDirectory = entry.is_directory(error);
			if (item.IsDirectory) {
				for (auto it = std::filesystem::directory_iterator(item.Path, error); !error && it != std::filesystem::directory_iterator(); it.increment(error))
					if (!IsBuildOutput(it->path())) item.ChildCount++;
			}
			else {
				item.Size = entry.file_size(error);
			}
			return item;
		}

		void Sort(std::vector<DirectoryEntry>& entries) {
			std::sort(entries.begin(), entries.end(), [](const DirectoryEntry& a, const DirectoryEntry& b) {
				if (a.IsDirectory != b.IsDirectory) return a.IsDirectory;
				return Lower(a.Path.filename().string()) < Lower(b.Path.filename().string());
			});
		}

		bool HasFolders(const std::filesystem::path& directory) {
			std::error_code error;
			for (auto it = std::filesystem::directory_iterator(directory, error); !error && it != std::filesystem::directory_iterator(); it.increment(error))
				if (it->is_directory(error) && !IsBuildOutput(it->path())) return true;
			return false;
		}
	}

	const std::vector<DirectoryEntry>& DirectoryListing::Get(const std::filesystem::path& directory, double now) {
		if (directory != m_Directory || now - m_ReadTime > kInterval) {
			m_Entries = Read(directory);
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
			if (it->is_directory(error) && !IsBuildOutput(it->path())) list.Folders.push_back({ it->path(), HasFolders(it->path()) });
		std::sort(list.Folders.begin(), list.Folders.end(), [](const FolderEntry& a, const FolderEntry& b) {
			return Lower(a.Path.filename().string()) < Lower(b.Path.filename().string());
		});
		return list.Folders;
	}

	const std::vector<DirectoryEntry>& DirectoryListing::Search(const std::filesystem::path& directory, const std::string& text, double now) {
		if (directory == m_SearchDirectory && text == m_SearchText && m_SearchGeneration == m_Generation && now - m_SearchTime <= kSearchInterval) return m_Found;
		m_SearchDirectory = directory;
		m_SearchText = text;
		m_SearchTime = now;
		m_SearchGeneration = m_Generation;
		m_Found.clear();
		const std::string wanted = Lower(text);
		std::error_code error;
		for (auto it = std::filesystem::recursive_directory_iterator(directory, std::filesystem::directory_options::skip_permission_denied, error);
			!error && it != std::filesystem::recursive_directory_iterator() && m_Found.size() < kMostFound; it.increment(error)) {
			if (IsBuildOutput(it->path())) { it.disable_recursion_pending(); continue; }
			if (Lower(it->path().filename().string()).find(wanted) != std::string::npos) m_Found.push_back(Describe(*it));
		}
		Sort(m_Found);
		return m_Found;
	}

	std::vector<DirectoryEntry> DirectoryListing::Read(const std::filesystem::path& directory) {
		std::vector<DirectoryEntry> entries;
		std::error_code error;
		for (const auto& entry : std::filesystem::directory_iterator(directory, error)) if (!IsBuildOutput(entry.path())) entries.push_back(Describe(entry));
		Sort(entries);
		return entries;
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
