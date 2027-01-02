#include "stpch.h"
#include "HairAsset.h"

#include "Log/Log.h"
#include "Project/Project.h"
#include "Scene/Serialization/HairYaml.h"
#include "Serialization/YamlMath.h"

#include <yaml-cpp/yaml.h>

#include <atomic>
#include <fstream>
#include <unordered_map>

namespace Lunex {

	namespace {
		uint64_t NextVersion() {
			static std::atomic<uint64_t> last{ 0 };
			return ++last;
		}

		void NoGroups(Nature::HairStyle& style, Nature::HairPhysics& physics) {
			style.DensityGroup.clear(); style.LengthGroup.clear(); physics.HoldGroup.clear();
			style.DensityInvert = style.LengthInvert = physics.HoldInvert = false;
		}

		// Throws when the text is not a hairstyle
		void Read(const YAML::Node& data, HairAsset& asset) {
			const YAML::Node style = data["Style"];
			if (!style || !style.IsMap()) throw std::runtime_error("it has no Style");
			Nature::HairStyle read;
			Nature::HairPhysics physics;
			HairYaml::ReadStyle(style, read, "Hairstyle");
			HairYaml::ReadPhysics(data["Physics"], physics, "Hairstyle");
			NoGroups(read, physics);
			asset.Style = std::move(read);
			asset.Physics = std::move(physics);
			asset.Material = data["Material"].as<std::string>("");
			asset.Model = data["Model"].as<std::string>("");
			asset.Meter = data["Meter"].as<float>(1.0f);
			asset.Head = {};
			if (const YAML::Node head = data["Head"]; head && head.IsMap()) {
				asset.Head.Center = head["Center"].as<glm::vec3>(glm::vec3(0.0f));
				asset.Head.Radius = head["Radius"].as<float>(0.0f);
			}
		}
	}

	std::string HairAsset::FileText() const {
		Nature::HairStyle style = Style;
		Nature::HairPhysics physics = Physics;
		NoGroups(style, physics);
		YAML::Emitter out;
		out << YAML::BeginMap << YAML::Key << "Hair" << YAML::Value << Name;
		if (!Material.empty()) out << YAML::Key << "Material" << YAML::Value << Project::StoredAssetPath(Material);
		if (!Model.empty()) out << YAML::Key << "Model" << YAML::Value << Project::StoredAssetPath(Model);
		out << YAML::Key << "Head" << YAML::Value << YAML::BeginMap << YAML::Key << "Center" << YAML::Value << Head.Center << YAML::Key << "Radius" << YAML::Value << Head.Radius << YAML::EndMap;
		out << YAML::Key << "Meter" << YAML::Value << Meter;
		out << YAML::Key << "Style" << YAML::Value << YAML::BeginMap;
		HairYaml::WriteStyle(out, style);
		out << YAML::EndMap;
		out << YAML::Key << "Physics" << YAML::Value;
		HairYaml::WritePhysics(out, physics);
		out << YAML::EndMap;
		return out.c_str();
	}

	void HairAsset::FromText(const std::string& text) {
		try {
			Read(YAML::Load(text), *this);
			m_Version = NextVersion();
		}
		catch (const std::exception& e) { LNX_LOG_ERROR("Hairstyle: {0}", e.what()); }
	}

	bool HairAsset::Save() {
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path);
		if (!file) return false;
		file << FileText();
		file.close();
		if (!file) return false;
		m_LoadedTime = std::filesystem::last_write_time(Path, ec);   // (what is in the cache is this one)
		m_Version = NextVersion();
		return true;
	}

	Ref<HairAsset> HairAsset::Load(const std::filesystem::path& path) {
		try {
			auto asset = CreateRef<HairAsset>();
			Read(YAML::LoadFile(path.string()), *asset);
			asset->Path = path;
			asset->Name = path.stem().string();   // the one inside is old in a copied or renamed file
			asset->m_Version = NextVersion();
			std::error_code ec;
			asset->m_LoadedTime = std::filesystem::last_write_time(path, ec);
			return asset;
		}
		catch (const std::exception& e) {
			LNX_LOG_WARN("Hairstyle: cannot load {0}: {1}", path.string(), e.what());
			return nullptr;
		}
	}

	Ref<HairAsset> HairAsset::GetOrLoad(const std::filesystem::path& path) {
		static std::unordered_map<std::string, Ref<HairAsset>> cache;
		// (a file that cannot be read is not tried again until it changes: this is asked on every frame)
		static std::unordered_map<std::string, std::filesystem::file_time_type> bad;
		std::error_code ec;
		if (path.empty() || !std::filesystem::is_regular_file(path, ec)) return nullptr;
		const std::filesystem::path real = std::filesystem::weakly_canonical(path, ec);
		const auto time = std::filesystem::last_write_time(path, ec);
		const std::string key = real.string();
		Ref<HairAsset>& cached = cache[key];
		if (cached && (ec || cached->m_LoadedTime == time)) return cached;
		if (const auto it = bad.find(key); it != bad.end() && it->second == time) return cached;
		if (auto asset = Load(real)) { cached = asset; bad.erase(key); }
		else bad[key] = time;
		return cached;
	}

}
