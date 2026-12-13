#pragma once

/**
 * @file DirectoryNavigator.h
 * @brief The folder the browser shows, inside a root it never leaves, with a back / forward
 * history like a file explorer. Every change returns true so the caller can react (selection).
 */

#include <filesystem>
#include <vector>

namespace Lunex {

	class DirectoryNavigator {
	public:
		void Reset(const std::filesystem::path& root);

		const std::filesystem::path& Root() const { return m_Root; }
		const std::filesystem::path& Current() const { return m_Current; }

		bool Open(const std::filesystem::path& directory);   // new history entry
		bool Back();
		bool Forward();
		bool Up();                                            // parent, never above the root

		bool CanGoBack() const { return m_Index > 0; }
		bool CanGoForward() const { return m_Index + 1 < static_cast<int>(m_History.size()); }

	private:
		std::filesystem::path m_Root;
		std::filesystem::path m_Current;
		std::vector<std::filesystem::path> m_History;
		int m_Index = 0;
	};

}
