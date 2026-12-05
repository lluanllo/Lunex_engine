#include "stpch.h"
#include "ShaderSource.h"

#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace Lunex {

	namespace {

		std::mutex s_Mutex;
		std::unordered_map<std::string, std::string> s_Cache;

		bool ReadText(const std::filesystem::path& file, std::string& text) {
			std::ifstream in(file, std::ios::binary);
			if (!in) return false;
			std::ostringstream ss;
			ss << in.rdbuf();
			text = ss.str();
			if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
				text.erase(0, 3);
			return true;
		}

		// The quoted path of an #include line, empty if the line is something else
		std::string IncludeOf(const std::string& line) {
			size_t i = line.find_first_not_of(" \t");
			if (i == std::string::npos || line.compare(i, 8, "#include") != 0) return {};
			const size_t open = line.find('"', i + 8);
			const size_t close = open == std::string::npos ? open : line.find('"', open + 1);
			if (close == std::string::npos) return {};
			return line.substr(open + 1, close - open - 1);
		}

		bool Expand(const std::filesystem::path& file, std::unordered_set<std::string>& seen, std::string& out) {
			const std::filesystem::path normal = file.lexically_normal();
			if (!seen.insert(normal.generic_string()).second) return true;
			std::string text;
			if (!ReadText(normal, text)) return false;
			size_t start = 0;
			while (start < text.size()) {
				size_t end = text.find('\n', start);
				end = end == std::string::npos ? text.size() : end + 1;
				std::string line = text.substr(start, end - start);
				std::string trimmed = line;
				while (!trimmed.empty() && (trimmed.back() == '\n' || trimmed.back() == '\r')) trimmed.pop_back();
				const std::string include = IncludeOf(trimmed);
				if (include.empty())
					out += line;
				else if (!Expand(normal.parent_path() / include, seen, out)) {
					LNX_LOG_ERROR("Shader {0}: missing include \"{1}\"", normal.generic_string(), include);
					out += "#error missing include \"" + include + "\"\n";
				}
				start = end;
			}
			return true;
		}

	}

	const std::filesystem::path& ShaderSource::Root() {
		static const std::filesystem::path root = "assets/shaders";
		return root;
	}

	std::string ShaderSource::Load(const std::string& path) {
		{
			std::lock_guard<std::mutex> lock(s_Mutex);
			if (auto it = s_Cache.find(path); it != s_Cache.end()) return it->second;
		}
		std::unordered_set<std::string> seen;
		std::string source;
		if (!Expand(Root() / path, seen, source)) {
			LNX_LOG_ERROR("Shader {0} not found under {1}", path, Root().generic_string());
			return {};
		}
		std::lock_guard<std::mutex> lock(s_Mutex);
		s_Cache[path] = source;
		return source;
	}

	std::string ShaderSource::LoadFile(const std::filesystem::path& file) {
		std::unordered_set<std::string> seen;
		std::string source;
		if (!Expand(file, seen, source)) {
			LNX_LOG_ERROR("Shader file {0} not found", file.generic_string());
			return {};
		}
		return source;
	}

	void ShaderSource::ClearCache() {
		std::lock_guard<std::mutex> lock(s_Mutex);
		s_Cache.clear();
	}

}
