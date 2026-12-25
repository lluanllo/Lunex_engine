#include "stpch.h"
#include "ScriptDependencies.h"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace Lunex::ScriptBuild {

	namespace fs = std::filesystem;

	namespace {
		struct ScannedIncludes {
			fs::file_time_type Time{};
			std::vector<std::string> Quoted;   // the names of its #include "..."
		};
		std::mutex s_IncludesMutex;
		std::unordered_map<std::string, ScannedIncludes> s_Includes;   // by path; read again when the file changes

		std::vector<std::string> QuotedIncludes(const fs::path& file, fs::file_time_type time) {
			const std::string key = file.string();
			{
				std::scoped_lock lock(s_IncludesMutex);
				const auto it = s_Includes.find(key);
				if (it != s_Includes.end() && it->second.Time == time) return it->second.Quoted;
			}
			ScannedIncludes scanned{ time };
			std::ifstream in(file);
			for (std::string line; std::getline(in, line);) {
				size_t p = line.find_first_not_of(" \t");
				if (p == std::string::npos || line[p] != '#') continue;
				p = line.find_first_not_of(" \t", p + 1);
				if (p == std::string::npos || line.compare(p, 7, "include") != 0) continue;
				p = line.find_first_not_of(" \t", p + 7);
				if (p == std::string::npos || line[p] != '"') continue;
				const size_t end = line.find('"', p + 1);
				if (end != std::string::npos) scanned.Quoted.push_back(line.substr(p + 1, end - p - 1));
			}
			std::scoped_lock lock(s_IncludesMutex);
			return (s_Includes[key] = std::move(scanned)).Quoted;
		}

		// The project's "Scripts" folder above the script, else the script's own folder
		fs::path ScriptsFolder(const fs::path& scriptFile) {
			for (fs::path folder = scriptFile.parent_path(); folder.has_relative_path(); folder = folder.parent_path())
				if (folder.filename() == "Scripts") return folder;
			return scriptFile.parent_path();
		}

		// The newest of the sources and the headers they include (at any depth).
		// Names that are not next to the includer or in the scripts folder are the engine's
		fs::file_time_type NewestTime(std::vector<fs::path> pending, const fs::path& scripts) {
			fs::file_time_type newest = fs::file_time_type::min();
			std::unordered_set<std::string> visited;
			while (!pending.empty()) {
				const fs::path file = std::move(pending.back());
				pending.pop_back();
				std::error_code ec;
				const auto time = fs::last_write_time(file, ec);
				if (ec || !visited.insert(file.lexically_normal().string()).second) continue;
				newest = std::max(newest, time);
				for (const std::string& name : QuotedIncludes(file, time)) {
					fs::path header = file.parent_path() / name;
					if (!fs::is_regular_file(header, ec)) header = scripts / name;
					if (fs::is_regular_file(header, ec)) pending.push_back(header);
				}
			}
			return newest;
		}
	}

	fs::file_time_type NewestSourceTime(const fs::path& scriptFile, const std::vector<fs::path>& extraSources) {
		std::vector<fs::path> sources = extraSources;
		sources.push_back(scriptFile);
		return NewestTime(std::move(sources), ScriptsFolder(scriptFile));
	}

}
