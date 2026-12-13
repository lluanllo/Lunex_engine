#pragma once

/**
 * @file AssetClipboard.h
 * @brief Copy / Cut / Paste of files in the browser. A cut is pasted once, a copy many times.
 */

#include <filesystem>
#include <vector>

namespace Lunex {

	class AssetClipboard {
	public:
		void Copy(std::vector<std::filesystem::path> items);
		void Cut(std::vector<std::filesystem::path> items);
		void PasteInto(const std::filesystem::path& folder);

		bool CanPaste() const { return m_Operation != Operation::None && !m_Items.empty(); }

	private:
		enum class Operation { None, Copy, Cut };
		Operation m_Operation = Operation::None;
		std::vector<std::filesystem::path> m_Items;
	};

}
