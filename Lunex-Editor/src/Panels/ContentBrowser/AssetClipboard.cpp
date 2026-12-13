#include "stpch.h"
#include "AssetClipboard.h"
#include "AssetFileOperations.h"

namespace Lunex {

	void AssetClipboard::Copy(std::vector<std::filesystem::path> items) {
		m_Items = std::move(items);
		m_Operation = Operation::Copy;
		LNX_LOG_INFO("Copied {0} item(s) to clipboard", m_Items.size());
	}

	void AssetClipboard::Cut(std::vector<std::filesystem::path> items) {
		m_Items = std::move(items);
		m_Operation = Operation::Cut;
		LNX_LOG_INFO("Cut {0} item(s) to clipboard", m_Items.size());
	}

	void AssetClipboard::PasteInto(const std::filesystem::path& folder) {
		if (!CanPaste()) return;
		const bool move = m_Operation == Operation::Cut;
		AssetFiles::PasteInto(folder, m_Items, move);
		if (move) {
			m_Items.clear();
			m_Operation = Operation::None;
		}
	}

}
