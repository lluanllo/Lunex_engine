#include "stpch.h"
#include "DocumentRecovery.h"

#include <fstream>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		constexpr const char* kFolder = "AutosaveDocuments";
		constexpr const char* kCopies = "Copies";
		constexpr const char* kReplaced = "Replaced";
		constexpr const char* kHalf = ".writing";   // a copy that was not finished
	}

	DocumentRecovery::DocumentRecovery(fs::path project, fs::path assets) : m_Assets(std::move(assets)) {
		if (!project.empty() && !m_Assets.empty()) m_Folder = project / "Cache" / kFolder;
	}

	static fs::path Inside(const fs::path& assets, const fs::path& file) {
		std::error_code error;
		const fs::path relative = fs::relative(file, assets, error);
		if (error || relative.empty() || *relative.begin() == ".." || relative == ".") return {};
		return relative;
	}

	fs::path DocumentRecovery::CopyOf(const fs::path& file) const {
		if (m_Folder.empty() || file.empty()) return {};
		const fs::path relative = Inside(m_Assets, file);
		return relative.empty() ? fs::path() : m_Folder / kCopies / relative;
	}

	fs::path DocumentRecovery::ReplacedOf(const fs::path& file) const {
		if (m_Folder.empty() || file.empty()) return {};
		const fs::path relative = Inside(m_Assets, file);
		return relative.empty() ? fs::path() : m_Folder / kReplaced / relative;
	}

	bool DocumentRecovery::Keep(const fs::path& file, const std::string& text) const {
		const fs::path copy = CopyOf(file);
		if (copy.empty() || text.empty()) return false;
		std::error_code error;
		fs::create_directories(copy.parent_path(), error);
		// Whole or not at all: the program may end in the middle
		fs::path half = copy;
		half += kHalf;
		{
			std::ofstream out(half, std::ios::binary | std::ios::trunc);
			out << text;
			out.close();
			if (!out) return false;
		}
		fs::rename(half, copy, error);
		return !error;
	}

	void DocumentRecovery::Drop(const fs::path& file) const {
		const fs::path copy = CopyOf(file);
		std::error_code error;
		if (!copy.empty()) fs::remove(copy, error);
	}

	std::vector<DocumentRecovery::Lost> DocumentRecovery::Find() const {
		std::vector<Lost> lost;
		if (m_Folder.empty()) return lost;
		std::error_code error;
		const fs::path copies = m_Folder / kCopies;
		std::vector<fs::path> old;
		for (fs::recursive_directory_iterator it(copies, error), end; !error && it != end; it.increment(error)) {
			std::error_code failed;
			if (!it->is_regular_file(failed)) continue;
			if (it->path().extension() == kHalf) { old.push_back(it->path()); continue; }
			const fs::path file = m_Assets / it->path().lexically_relative(copies);
			const auto saved = fs::last_write_time(file, failed);
			if (!failed && saved >= it->last_write_time(failed)) old.push_back(it->path());
			else lost.push_back({ it->path(), file });
		}
		for (const fs::path& copy : old) fs::remove(copy, error);
		return lost;
	}

	bool DocumentRecovery::Restore(const Lost& lost) const {
		std::error_code error;
		if (fs::exists(lost.File, error)) {
			const fs::path replaced = ReplacedOf(lost.File);
			if (replaced.empty()) return false;
			fs::create_directories(replaced.parent_path(), error);
			if (!fs::copy_file(lost.File, replaced, fs::copy_options::overwrite_existing, error)) return false;
		}
		else fs::create_directories(lost.File.parent_path(), error);
		if (!fs::copy_file(lost.Copy, lost.File, fs::copy_options::overwrite_existing, error)) return false;
		// Now, not when it was kept: who has read the document sees that it changed
		fs::last_write_time(lost.File, fs::file_time_type::clock::now(), error);
		fs::remove(lost.Copy, error);
		return true;
	}

}
