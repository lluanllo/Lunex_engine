#include "stpch.h"
#include "Project.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <system_error>
#include <unordered_map>

namespace Lunex {

	namespace {
		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}
	}

	std::filesystem::path Project::GetAssetFileSystemPath(const std::filesystem::path& path) const {
		return m_AssetDirectory / path;
	}
	
	std::filesystem::path Project::GetAssetRelativePath(const std::filesystem::path& path) const {
		return std::filesystem::relative(path, m_AssetDirectory);
	}

	std::filesystem::path Project::AnchorToAssets(const std::filesystem::path& stored) {
		if (!s_ActiveProject || stored.empty()) return {};
		const std::filesystem::path& assets = s_ActiveProject->GetAssetDirectory();
		std::filesystem::path folder = assets.filename().empty() ? assets.parent_path().filename() : assets.filename();
		const std::string name = Lower(folder.string());
		if (name.empty()) return {};

		// Both separators split on Windows, so "assets\../x/Assets\a.png" has its parts
		const std::vector<std::filesystem::path> parts(stored.begin(), stored.end());
		for (size_t i = parts.size(); i-- > 0;) {
			if (Lower(parts[i].string()) != name) continue;
			if (i + 1 >= parts.size()) return {};
			std::filesystem::path tail;
			for (size_t j = i + 1; j < parts.size(); ++j) tail /= parts[j];
			return (assets / tail).lexically_normal();
		}
		return {};
	}

	std::string Project::StoredAssetPath(const std::filesystem::path& path) {
		if (path.empty() || !s_ActiveProject || path.is_relative()) return path.string();
		const std::filesystem::path inside = path.lexically_normal().lexically_relative(s_ActiveProject->GetAssetDirectory().lexically_normal());
		if (inside.empty() || *inside.begin() == "..") return path.string();
		return inside.generic_string();
	}

	std::filesystem::path Project::ResolveAssetPath(const std::filesystem::path& stored) {
		if (stored.empty() || !s_ActiveProject) return stored;
		std::error_code ec;
		if (stored.is_absolute()) {
			if (std::filesystem::exists(stored, ec)) return stored;
			const std::filesystem::path anchored = AnchorToAssets(stored);
			return !anchored.empty() && std::filesystem::exists(anchored, ec) ? anchored : stored;
		}
		// The systems ask for the same files on every frame: what was there a moment ago is not asked to the disk again
		struct Found { std::filesystem::path Path; std::chrono::steady_clock::time_point When; };
		thread_local std::unordered_map<std::filesystem::path::string_type, Found> t_Found;
		thread_local std::filesystem::path t_Assets;
		const std::filesystem::path& assets = s_ActiveProject->GetAssetDirectory();
		if (t_Assets.native() != assets.native()) { t_Found.clear(); t_Assets = assets; }
		const auto now = std::chrono::steady_clock::now();
		const auto known = t_Found.find(stored.native());
		if (known != t_Found.end() && now - known->second.When < std::chrono::milliseconds(500)) return known->second.Path;
		const std::filesystem::path inAssets = assets / stored;
		if (std::filesystem::exists(inAssets, ec)) { t_Found[stored.native()] = { inAssets, now }; return inAssets; }
		const std::filesystem::path anchored = AnchorToAssets(stored);
		if (!anchored.empty() && std::filesystem::exists(anchored, ec)) return anchored;
		// Relative to the working folder (the editor's, when it was started from its project folder)
		if (std::filesystem::exists(stored, ec)) return std::filesystem::absolute(stored, ec).lexically_normal();
		return inAssets;
	}

}
