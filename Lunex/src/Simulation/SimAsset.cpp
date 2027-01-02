#include "stpch.h"
#include "SimAsset.h"

#include "SimGraph.h"

#include <yaml-cpp/yaml.h>

#include <fstream>
#include <unordered_map>

namespace Lunex::Sim {

	namespace {
		std::unordered_map<std::string, Ref<SimAsset>>& Cache() {
			static std::unordered_map<std::string, Ref<SimAsset>> cache;
			return cache;
		}
		std::string KeyOf(const std::filesystem::path& path) {
			std::error_code ec;
			return std::filesystem::weakly_canonical(path, ec).string();
		}
	}

	std::string SimAsset::FileText() const {
		if (!Graph) return {};
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Simulation" << YAML::Value << Name;
		out << YAML::Key << "Graph" << YAML::Value;
		Graph->Serialize(out);
		out << YAML::EndMap;
		return out.c_str();
	}

	bool SimAsset::Save() {
		if (!Graph) return false;
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path);
		if (!file) return false;
		file << FileText();
		file.close();
		m_LoadedTime = std::filesystem::last_write_time(Path, ec);
		m_SavedVersion = Graph->GetVersion();
		return true;
	}

	Ref<SimAsset> SimAsset::Load(const std::filesystem::path& path) {
		YAML::Node data;
		try { data = YAML::LoadFile(path.string()); }
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Simulation: cannot load {0}: {1}", path.string(), e.what());
			return nullptr;
		}
		auto asset = CreateRef<SimAsset>();
		asset->Path = path;
		asset->Name = path.stem().string();   // the one inside is old in a copied or renamed file
		asset->Graph = std::make_shared<Graph::NodeGraph>(&Registry());
		if (data["Graph"]) asset->Graph->Deserialize(data["Graph"]);
		std::error_code ec;
		asset->m_LoadedTime = std::filesystem::last_write_time(path, ec);
		asset->m_SavedVersion = asset->Graph->GetVersion();
		return asset;
	}

	Ref<SimAsset> SimAsset::GetOrLoad(const std::filesystem::path& path) {
		auto& cache = Cache();
		const std::string key = KeyOf(path);
		std::error_code ec;
		const auto time = std::filesystem::last_write_time(path, ec);
		auto it = cache.find(key);
		if (it != cache.end() && it->second) {
			const Ref<SimAsset>& cached = it->second;
			const bool editedHere = cached->Graph && cached->Graph->GetVersion() != cached->m_SavedVersion;
			if (ec || editedHere || cached->m_LoadedTime == time) return cached;
		}
		if (ec) return nullptr;
		auto asset = Load(path);
		if (asset) cache[key] = asset;
		return asset;
	}

	Ref<SimAsset> SimAsset::CreateNew(const std::filesystem::path& path, const std::string& preset) {
		auto asset = CreateRef<SimAsset>();
		asset->Path = path;
		asset->Name = path.stem().string();
		asset->Graph = std::make_shared<Graph::NodeGraph>(&Registry());
		if (preset.empty() || !BuildPreset(*asset->Graph, preset)) InitializeGraph(*asset->Graph);
		asset->Save();
		Cache()[KeyOf(path)] = asset;
		return asset;
	}

}
