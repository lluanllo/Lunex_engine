#pragma once

/**
 * @file AssetSelection.h
 * @brief The selected files of the browser and the click rules of a file explorer:
 * click selects, Ctrl+click toggles, Shift+click selects the range from the last click.
 */

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace Lunex {

	class AssetSelection {
	public:
		// visibleItems: the items in the order shown, for Shift ranges
		void Click(const std::filesystem::path& path, bool ctrl, bool shift, const std::vector<std::filesystem::path>& visibleItems);
		// Right click keeps a selection that contains the item, else selects only it
		void Focus(const std::filesystem::path& path);

		bool Contains(const std::filesystem::path& path) const { return m_Items.count(path.string()) != 0; }
		void Add(const std::filesystem::path& path);
		void Toggle(const std::filesystem::path& path);
		void SelectRange(const std::filesystem::path& from, const std::filesystem::path& to, const std::vector<std::filesystem::path>& visibleItems);
		void Clear();

		bool Empty() const { return m_Items.empty(); }
		size_t Count() const { return m_Items.size(); }
		std::vector<std::filesystem::path> Paths() const;

		// The file grid edits the set itself (box selection)
		std::set<std::string>& Items() { return m_Items; }

	private:
		std::set<std::string> m_Items;
		std::filesystem::path m_Last;   // anchor of Shift ranges
	};

}
