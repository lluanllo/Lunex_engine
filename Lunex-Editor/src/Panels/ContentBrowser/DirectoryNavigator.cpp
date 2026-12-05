#include "stpch.h"
#include "DirectoryNavigator.h"

namespace Lunex {

	void DirectoryNavigator::Reset(const std::filesystem::path& root) {
		m_Root = root;
		m_Current = root;
		m_History = { root };
		m_Index = 0;
	}

	bool DirectoryNavigator::Open(const std::filesystem::path& directory) {
		if (directory == m_Current) return false;
		m_History.erase(m_History.begin() + m_Index + 1, m_History.end());   // drop the forward branch
		m_History.push_back(directory);
		m_Index = static_cast<int>(m_History.size()) - 1;
		m_Current = directory;
		return true;
	}

	bool DirectoryNavigator::Back() {
		if (!CanGoBack()) return false;
		m_Current = m_History[--m_Index];
		return true;
	}

	bool DirectoryNavigator::Forward() {
		if (!CanGoForward()) return false;
		m_Current = m_History[++m_Index];
		return true;
	}

	bool DirectoryNavigator::Up() {
		if (m_Current == m_Root) return false;
		return Open(m_Current.parent_path());
	}

}
