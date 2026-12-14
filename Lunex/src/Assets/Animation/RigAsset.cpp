#include "stpch.h"
#include "RigAsset.h"

#include "Animation/Serialization/AnimYaml.h"
#include "FileCache.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <atomic>
#include <fstream>
#include <sstream>

namespace Lunex {

	namespace {
		// Versions are unique across reloads, so a component never mistakes a new file for the one it copied
		std::atomic<uint64_t> s_NextVersion{ 1 };
		FileCache<RigAsset> s_Cache;
	}

	uint64_t RigAsset::NextVersion() { return s_NextVersion++; }

	RigAsset::RigAsset() : Asset("New Rig"), m_Version(s_NextVersion++) {}
	RigAsset::RigAsset(const std::string& name) : Asset(name), m_Version(s_NextVersion++) {}

	std::string RigAsset::ToText() const {
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Rig" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "ID" << YAML::Value << static_cast<uint64_t>(m_ID);
		out << YAML::Key << "FrameRate" << YAML::Value << FrameRate;
		out << YAML::EndMap;
		Anim::Yaml::WriteFields(out, Setup);
		out << YAML::EndMap;
		return out.c_str();
	}

	bool RigAsset::FromText(const std::string& text) {
		YAML::Node data;
		try { data = YAML::Load(text); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("RigAsset: {0}", e.what()); return false; }
		if (auto header = data["Rig"]) {
			try {
				if (header["ID"]) SetID(UUID(header["ID"].as<uint64_t>()));
				FrameRate = header["FrameRate"].as<float>(24.0f);
			}
			catch (const YAML::Exception&) {}
		}
		Anim::Yaml::Read(data, Setup);
		m_Version = s_NextVersion++;
		return true;
	}

	bool RigAsset::SaveToFile(const std::filesystem::path& path) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		{
			std::ofstream fout(path);
			if (!fout) { LNX_LOG_ERROR("RigAsset: cannot write {0}", path.string()); return false; }
			fout << ToText();
		}
		m_FilePath = path;
		ClearDirty();
		return true;
	}

	Ref<RigAsset> RigAsset::LoadFromFile(const std::filesystem::path& path) {
		std::ifstream in(path);
		if (!in) { LNX_LOG_ERROR("RigAsset: cannot read {0}", path.string()); return nullptr; }
		std::stringstream text;
		text << in.rdbuf();
		auto asset = CreateRef<RigAsset>(path.stem().string());
		asset->m_FilePath = path;
		if (!asset->FromText(text.str())) return nullptr;
		asset->ClearDirty();
		asset->SetLoaded(true);
		return asset;
	}

	Ref<RigAsset> RigAsset::GetOrLoad(const std::filesystem::path& path) {
		return s_Cache.Get(path, [](const std::filesystem::path& p) { return LoadFromFile(p); },
			[](const RigAsset& a) { return a.IsDirty(); });
	}
}
