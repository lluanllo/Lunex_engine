#include "stpch.h"
#include "AssetSelection.h"

#include <algorithm>

namespace Lunex {

	void AssetSelection::Click(const std::filesystem::path& path, bool ctrl, bool shift, const std::vector<std::filesystem::path>& visibleItems) {
		if (ctrl) Toggle(path);
		else if (shift && !m_Last.empty()) SelectRange(m_Last, path, visibleItems);
		else if (!Contains(path)) {
			Clear();
			Add(path);
		}
		m_Last = path;
	}

	void AssetSelection::Focus(const std::filesystem::path& path) {
		if (Contains(path)) return;
		Clear();
		Add(path);
	}

	void AssetSelection::Add(const std::filesystem::path& path) {
		m_Items.insert(path.string());
		m_Last = path;
	}

	void AssetSelection::Toggle(const std::filesystem::path& path) {
		if (Contains(path)) m_Items.erase(path.string());
		else Add(path);
	}

	void AssetSelection::SelectRange(const std::filesystem::path& from, const std::filesystem::path& to, const std::vector<std::filesystem::path>& visibleItems) {
		const auto first = std::find(visibleItems.begin(), visibleItems.end(), from);
		const auto last = std::find(visibleItems.begin(), visibleItems.end(), to);
		if (first == visibleItems.end() || last == visibleItems.end()) return;
		const auto [begin, end] = std::minmax(first, last);
		for (auto it = begin; it <= end; ++it) m_Items.insert(it->string());
	}

	void AssetSelection::Clear() {
		m_Items.clear();
		m_Last.clear();
	}

	std::vector<std::filesystem::path> AssetSelection::Paths() const {
		return std::vector<std::filesystem::path>(m_Items.begin(), m_Items.end());
	}

}
