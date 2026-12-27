#include "stpch.h"
#include "NatureAsset.h"

#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <fstream>
#include <unordered_map>

namespace Lunex::Nature {

	std::string NatureAsset::FileText() const {
		YAML::Emitter out;
		out << YAML::BeginMap << YAML::Key << "Nature" << YAML::Value << Name << YAML::Key << "Recipe" << YAML::Value;
		Write(out, Of);
		out << YAML::EndMap;
		return out.c_str();
	}

	void NatureAsset::FromText(const std::string& text) {
		try { Of = Read(YAML::Load(text)["Recipe"]); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Nature: {0}", e.what()); }
	}

	bool NatureAsset::Save() {
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path);
		if (!file) return false;
		file << FileText();
		file.close();
		if (!file) return false;
		m_LoadedTime = std::filesystem::last_write_time(Path, ec);   // (what is in the cache is this one)
		return true;
	}

	Ref<NatureAsset> NatureAsset::Load(const std::filesystem::path& path) {
		try {
			const YAML::Node data = YAML::LoadFile(path.string());
			auto asset = CreateRef<NatureAsset>();
			asset->Path = path;
			asset->Name = path.stem().string();   // the one inside is old in a copied or renamed file
			asset->Of = Read(data["Recipe"]);
			std::error_code ec;
			asset->m_LoadedTime = std::filesystem::last_write_time(path, ec);
			return asset;
		}
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Nature: cannot load {0}: {1}", path.string(), e.what());
			return nullptr;
		}
	}

	Ref<NatureAsset> NatureAsset::GetOrLoad(const std::filesystem::path& path) {
		static std::unordered_map<std::string, Ref<NatureAsset>> cache;
		std::error_code ec;
		if (path.empty() || !std::filesystem::is_regular_file(path, ec)) return nullptr;
		const std::filesystem::path real = std::filesystem::weakly_canonical(path, ec);
		const auto time = std::filesystem::last_write_time(path, ec);
		Ref<NatureAsset>& cached = cache[real.string()];
		if (cached && (ec || cached->m_LoadedTime == time)) return cached;
		if (auto asset = Load(real)) cached = asset;
		return cached;
	}

}
