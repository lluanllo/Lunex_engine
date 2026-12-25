#include "stpch.h"
#include "AssetIdentity.h"

#include "Core/UUID.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace Lunex {

	namespace {
		namespace fs = std::filesystem;

		// Where each format keeps it (as AssetDatabase::GenerateAssetID reads it)
		struct Format { const char* Extension; const char* Header; const char* Field; };
		constexpr Format kFormats[] = {
			{ ".lumat", "Material", "ID" }, { ".lumesh", "MeshAsset", "ID" }, { ".luprefab", "Prefab", "UUID" },
			{ ".luanim", "Animation", "ID" }, { ".luaction", "Action", "ID" }, { ".lurig", "Rig", "ID" },
			{ ".luanimgraph", "AnimGraph", "ID" } };

		bool GiveNewID(const fs::path& file) {
			std::string extension = file.extension().string();
			std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			const auto format = std::find_if(std::begin(kFormats), std::end(kFormats), [&](const Format& f) { return extension == f.Extension; });
			if (format == std::end(kFormats)) return false;

			std::string text;
			{
				std::ifstream in(file, std::ios::binary);
				std::ostringstream all;
				all << in.rdbuf();
				text = all.str();
			}
			std::string old;
			try {
				const YAML::Node data = YAML::Load(text);
				if (data[format->Header] && data[format->Header][format->Field]) old = data[format->Header][format->Field].as<std::string>();
			}
			catch (const YAML::Exception& e) {
				LNX_LOG_WARN("{0} keeps the ID of its original: {1}", file.string(), e.what());
				return false;
			}
			if (old.empty()) return false;

			// Only that number is replaced: the rest of the file stays byte for byte
			const size_t header = text.find(std::string(format->Header) + ":");
			const std::string field = std::string(format->Field) + ": ";
			const size_t at = header == std::string::npos ? std::string::npos : text.find(field + old, header);
			if (at == std::string::npos) {
				LNX_LOG_WARN("{0} keeps the ID of its original: not found in the text", file.string());
				return false;
			}
			text.replace(at + field.size(), old.size(), std::to_string(static_cast<uint64_t>(UUID())));
			std::ofstream out(file, std::ios::binary | std::ios::trunc);
			out << text;
			return static_cast<bool>(out);
		}
	}

	size_t GiveNewAssetIDs(const fs::path& path) {
		std::error_code error;
		if (!fs::is_directory(path, error)) return GiveNewID(path) ? 1 : 0;
		size_t changed = 0;
		for (fs::recursive_directory_iterator it(path, error), end; it != end && !error; it.increment(error))
			if (it->is_regular_file(error) && GiveNewID(it->path())) changed++;
		return changed;
	}

}
