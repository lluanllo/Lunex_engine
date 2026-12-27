#include "stpch.h"
#include "ProjectCopy.h"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		bool IsMadeAgain(const fs::directory_entry& entry, bool atRoot) {
			if (!atRoot) return false;
			const std::string name = entry.path().filename().string(), extension = entry.path().extension().string();
			std::error_code error;
			if (entry.is_directory(error)) return name == ".git" || name == ".vs" || name == "Cache" || name == "Crashes";
			// (the solution is called like the project)
			return extension == ".log" || extension == ".sln" || extension == ".vcxproj" || extension == ".filters" || extension == ".user";
		}

		// The files of the engine are text: a path in one may have either slash, and be escaped
		std::vector<std::string> WaysToWrite(const fs::path& folder) {
			const std::string slashes = folder.generic_string() + "/";
			std::string back = slashes, escaped;
			std::replace(back.begin(), back.end(), '/', '\\');
			for (char c : back) escaped += c == '\\' ? std::string("\\\\") : std::string(1, c);
			return { slashes, escaped, back };
		}

		bool HasPaths(const fs::path& file) { return file.extension().string().starts_with(".lu"); }

		// False when nothing in it names the folder (then it is copied as it is)
		bool WriteWithout(const std::vector<std::string>& folder, const fs::path& from, const fs::path& to) {
			std::ifstream in(from, std::ios::binary);
			std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
			bool any = false;
			for (const std::string& way : folder)
				for (size_t at = text.find(way); at != std::string::npos; at = text.find(way, at)) { text.erase(at, way.size()); any = true; }
			if (!any) return false;
			std::ofstream out(to, std::ios::binary);
			out.write(text.data(), static_cast<std::streamsize>(text.size()));
			return out.good();
		}

		bool IsInside(const fs::path& path, const fs::path& folder) {
			const fs::path relative = path.lexically_relative(folder);
			return !relative.empty() && *relative.begin() != "..";
		}
	}

	std::vector<ProjectCopy::File> ProjectCopy::FilesOf(const fs::path& project, const fs::path& projectFile) {
		std::vector<File> files;
		std::error_code error;
		for (fs::recursive_directory_iterator it(project, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
			if (IsMadeAgain(*it, it.depth() == 0)) { it.disable_recursion_pending(); continue; }
			std::error_code ignored;
			if (!it->is_regular_file(ignored) || fs::equivalent(it->path(), projectFile, ignored)) continue;
			files.push_back({ it->path().lexically_relative(project), it->file_size(ignored) });
		}
		return files;
	}

	bool ProjectCopy::Start(const fs::path& project, const fs::path& projectFile, const fs::path& assets, const fs::path& to, std::string& error) {
		std::error_code code;
		const fs::path from = fs::weakly_canonical(project, code), target = fs::weakly_canonical(to, code);
		if (IsInside(target, from)) { error = "A project cannot be copied inside itself: " + target.string(); return false; }

		m_Files = FilesOf(from, projectFile);
		m_Bytes = 0;
		for (const File& file : m_Files) m_Bytes += file.Bytes;
		fs::create_directories(target, code);
		if (code) { error = "The folder cannot be made: " + target.string(); return false; }
		if (const fs::space_info space = fs::space(target, code); !code && space.available < m_Bytes) {
			error = "There is no room for the copy: it takes " + std::to_string(m_Bytes >> 20) + " MB and " + std::to_string(space.available >> 20) + " are free";
			return false;
		}

		m_Copied = 0;
		m_CopiedBytes = 0;
		m_Done = false;
		m_Error.clear();
		m_Thread = std::jthread([this, from, target, folder = WaysToWrite(assets)](std::stop_token stop) {
			for (const File& file : m_Files) {
				if (stop.stop_requested()) { m_Error = "Stopped"; break; }
				std::error_code failed;
				const fs::path destination = target / file.Relative;
				fs::create_directories(destination.parent_path(), failed);
				// (nothing that was there is written over)
				const bool written = HasPaths(file.Relative) && !fs::exists(destination, failed) && WriteWithout(folder, from / file.Relative, destination);
				if (!written && (!fs::copy_file(from / file.Relative, destination, fs::copy_options::none, failed) || failed)) {
					m_Error = file.Relative.string() + ": " + (failed ? failed.message() : "it was already there");
					break;
				}
				m_Copied++;
				m_CopiedBytes += file.Bytes;
			}
			m_Done = true;
		});
		return true;
	}

	float ProjectCopy::GetProgress(std::string& detail) const {
		detail = std::to_string(m_Copied.load()) + " of " + std::to_string(m_Files.size()) + " files";
		return m_Bytes ? static_cast<float>(static_cast<double>(m_CopiedBytes.load()) / static_cast<double>(m_Bytes)) : 1.0f;
	}

}
