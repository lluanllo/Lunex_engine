#pragma once

/**
 * @file ProjectCopy.h
 * @brief Copies the files of a project to another folder, on a thread of its own. Not copied: what is
 * made again (Cache, Visual Studio, logs), the history of Git (the copy is another project) and the
 * project file, which whoever asks writes with its new name. Old files name their assets with the whole
 * path: in the copy they are written from the asset folder, or it would go on using those of the first one.
 */

#include "Core/Core.h"

#include <atomic>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace Lunex {

	class ProjectCopy {
	public:
		struct File {
			std::filesystem::path Relative;
			uintmax_t Bytes = 0;
		};
		// What would be copied. `projectFile`: the one left out
		static std::vector<File> FilesOf(const std::filesystem::path& project, const std::filesystem::path& projectFile);

		// False, with why, when it cannot start: the folder is in the project, or there is no room for it
		bool Start(const std::filesystem::path& project, const std::filesystem::path& projectFile, const std::filesystem::path& assets,
			const std::filesystem::path& to, std::string& error);
		bool IsDone() const { return m_Done; }
		// 0..1, by size; `detail` says how many files
		float GetProgress(std::string& detail) const;
		// Once done. Empty: everything was copied
		const std::string& GetError() const { return m_Error; }

	private:
		std::vector<File> m_Files;
		uintmax_t m_Bytes = 0;
		std::atomic<size_t> m_Copied{ 0 };
		std::atomic<uintmax_t> m_CopiedBytes{ 0 };
		std::atomic<bool> m_Done{ false };
		std::string m_Error;                // written by the thread before m_Done
		std::jthread m_Thread;              // the last one: it uses the others
	};

}
