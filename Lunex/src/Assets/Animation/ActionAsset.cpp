#include "stpch.h"
#include "ActionAsset.h"

#include "Animation/Serialization/AnimYaml.h"
#include "FileCache.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <cmath>
#include <fstream>
#include <sstream>

namespace Lunex {

	ActionAsset::ActionAsset() : Asset("New Action") {}
	ActionAsset::ActionAsset(const std::string& name) : Asset(name) {}

	float ActionAsset::GetDurationSeconds() const {
		const glm::vec2 r = Data.Range();
		return FrameRate > 0.0f ? std::max(r.y - r.x, 0.0f) / FrameRate : 0.0f;
	}

	float ActionAsset::FrameAt(float seconds, bool loop) const {
		const glm::vec2 r = Data.Range();
		const float length = r.y - r.x;
		float f = seconds * FrameRate;
		if (length > 0.0f) {
			if (loop) { f = std::fmod(f, length); if (f < 0.0f) f += length; }
			else f = std::clamp(f, 0.0f, length);
		}
		return r.x + f;
	}

	void ActionAsset::Sample(const Skeleton& skeleton, float seconds, bool loop, std::vector<NodeTRS>& outLocal) const {
		Binding* b = nullptr;
		for (auto& x : m_Bindings) if (x.SkeletonPtr == &skeleton && x.Rig->NodeCount() == skeleton.Nodes.size()) { b = &x; break; }
		if (!b) {
			m_Bindings.push_back({ &skeleton, Anim::SkeletonRig::Build(skeleton), {} });
			b = &m_Bindings.back();
		}
		Anim::SampleAction(*b->Rig, skeleton, Data, FrameAt(seconds, loop), outLocal, b->Scratch);
	}

	std::string ActionAsset::ToText() const {
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Action" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "ID" << YAML::Value << static_cast<uint64_t>(m_ID);
		out << YAML::Key << "FrameRate" << YAML::Value << FrameRate;
		out << YAML::Key << "Loop" << YAML::Value << Loop;
		out << YAML::EndMap;
		out << YAML::Key << "Data" << YAML::Value;
		Anim::Yaml::Write(out, Data);
		out << YAML::EndMap;
		return out.c_str();
	}

	bool ActionAsset::FromText(const std::string& text) {
		YAML::Node data;
		try { data = YAML::Load(text); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("ActionAsset: {0}", e.what()); return false; }
		if (auto header = data["Action"]) {
			try {
				if (header["ID"]) SetID(UUID(header["ID"].as<uint64_t>()));
				FrameRate = header["FrameRate"].as<float>(30.0f);
				Loop = header["Loop"].as<bool>(true);
			}
			catch (const YAML::Exception&) {}
		}
		if (auto d = data["Data"]) Anim::Yaml::Read(d, Data);
		if (Data.Name.empty()) Data.Name = GetName();
		Data.InvalidateBindings();
		m_Version++;
		return true;
	}

	namespace { FileCache<ActionAsset> s_Cache; }

	bool ActionAsset::SaveToFile(const std::filesystem::path& path) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		{
			std::ofstream fout(path);
			if (!fout) { LNX_LOG_ERROR("ActionAsset: cannot write {0}", path.string()); return false; }
			fout << ToText();
		}
		m_FilePath = path;
		ClearDirty();
		s_Cache.SavedInPlace(path, this);
		return true;
	}

	Ref<ActionAsset> ActionAsset::LoadFromFile(const std::filesystem::path& path) {
		std::ifstream in(path);
		if (!in) { LNX_LOG_ERROR("ActionAsset: cannot read {0}", path.string()); return nullptr; }
		std::stringstream text;
		text << in.rdbuf();
		auto asset = CreateRef<ActionAsset>(path.stem().string());
		asset->m_FilePath = path;
		if (!asset->FromText(text.str())) return nullptr;
		asset->ClearDirty();
		asset->SetLoaded(true);
		return asset;
	}


	Ref<ActionAsset> ActionAsset::GetOrLoad(const std::filesystem::path& path) {
		return s_Cache.Get(path, [](const std::filesystem::path& p) { return LoadFromFile(p); },
			[](const ActionAsset& a) { return a.IsDirty(); });
	}

	Ref<ActionAsset> ActionAsset::FromClip(const Skeleton& skeleton, const AnimationClip& clip, float frameRate) {
		auto asset = CreateRef<ActionAsset>(clip.Name.empty() ? "Action" : clip.Name);
		asset->FrameRate = frameRate;
		Anim::BakeOptions o;
		o.FrameRate = frameRate;
		const auto rig = Anim::SkeletonRig::Build(skeleton);
		asset->Data = Anim::BakeClip(*rig, skeleton, clip, o);
		asset->MarkEdited();
		return asset;
	}
}
