#pragma once

/**
 * @file DocumentRecovery.h
 * @brief Copies of the documents of the asset editors that have changes nobody saved, in the project's
 * Cache/AutosaveDocuments folder, and what is found there after a crash. Files only: UnsavedWork decides when, and asks.
 */

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	class DocumentRecovery {
	public:
		struct Lost {
			std::filesystem::path Copy;      // what was being edited
			std::filesystem::path File;      // the document it belongs to
		};

		// `assets`: only the documents inside it are kept. Empty paths: no project, nothing is done
		DocumentRecovery(std::filesystem::path project, std::filesystem::path assets);

		// Empty: a file outside the assets
		std::filesystem::path CopyOf(const std::filesystem::path& file) const;
		bool Keep(const std::filesystem::path& file, const std::string& text) const;
		void Drop(const std::filesystem::path& file) const;

		// Copies newer than their document. The others are of a document that was saved after: they are removed
		std::vector<Lost> Find() const;
		// The copy becomes the document; what the document had stays in Cache/AutosaveDocuments/Replaced
		bool Restore(const Lost& lost) const;
		std::filesystem::path ReplacedOf(const std::filesystem::path& file) const;

	private:
		std::filesystem::path m_Folder, m_Assets;
	};

}
