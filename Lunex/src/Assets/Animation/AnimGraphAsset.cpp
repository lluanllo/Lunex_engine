#include "stpch.h"
#include "AnimGraphAsset.h"

#include "Animation/Serialization/AnimYaml.h"
#include "FileCache.h"
#include "Log/Log.h"
#include "Serialization/YamlMath.h"

#include <yaml-cpp/yaml.h>

#include <atomic>
#include <type_traits>
#include <fstream>
#include <sstream>

namespace Lunex {

	using namespace Anim;

	namespace {
		std::atomic<uint64_t> s_NextVersion{ 1 };
		FileCache<AnimGraphAsset> s_Cache;

		template<typename T> void ReadField(const YAML::Node& n, const char* key, T& v) {
			if (const YAML::Node x = n[key]) {
				try {
					if constexpr (std::is_enum_v<T>) v = static_cast<T>(x.as<int>());
					else v = x.as<T>();
				}
				catch (const YAML::Exception&) {}
			}
		}
		void GetVec2(const YAML::Node& n, const char* key, glm::vec2& v) {
			const YAML::Node x = n[key];
			if (x && x.IsSequence() && x.size() == 2) { try { v = { x[0].as<float>(), x[1].as<float>() }; } catch (const YAML::Exception&) {} }
		}

		void ReadMotion(const YAML::Node& n, Motion& m) {
			ReadField(n, "Type", m.Type); ReadField(n, "Clip", m.Clip); ReadField(n, "Loop", m.Loop); ReadField(n, "ParamX", m.ParamX); ReadField(n, "ParamY", m.ParamY);
			if (const YAML::Node ss = n["Samples"]; ss && ss.IsSequence())
				for (const auto& sn : ss) { MotionSample s; ReadField(sn, "Clip", s.Clip); GetVec2(sn, "Position", s.Position); ReadField(sn, "Speed", s.Speed); m.Samples.push_back(s); }
		}
	}

	AnimGraphAsset::AnimGraphAsset() : Asset("New Anim Graph") {}
	AnimGraphAsset::AnimGraphAsset(const std::string& name) : Asset(name) {}

	void AnimGraphAsset::Set(AnimGraphDocument document) {
		m_Doc = std::make_shared<AnimGraphDocument>(std::move(document));
		m_ParamVersion++;
		MarkDirty();
	}

	void AnimGraphAsset::Refresh() const {
		const uint64_t root = m_Doc->Root ? m_Doc->Root->GetVersion() : 0;
		if (m_Snapshot && root == m_SnapRoot && m_ParamVersion == m_SnapParams) return;
		m_Snapshot = std::make_shared<const AnimGraphDocument>(*m_Doc);
		m_SnapRoot = root;
		m_SnapParams = m_ParamVersion;
		m_Version = s_NextVersion++;
	}

	std::shared_ptr<const AnimGraphDocument> AnimGraphAsset::Get() const { Refresh(); return m_Snapshot; }
	uint64_t AnimGraphAsset::GetVersion() const { Refresh(); return m_Version; }

	std::string AnimGraphAsset::ToText() const {
		const AnimGraphDocument& d = *m_Doc;
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "AnimGraph" << YAML::Value << YAML::BeginMap << YAML::Key << "ID" << YAML::Value << static_cast<uint64_t>(m_ID)
			<< YAML::Key << "Version" << YAML::Value << 2 << YAML::EndMap;
		out << YAML::Key << "Parameters" << YAML::Value << YAML::BeginSeq;
		for (const auto& p : d.Parameters) {
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << p.Name << YAML::Key << "Type" << YAML::Value << int(p.Type)
				<< YAML::Key << "Default" << YAML::Value << p.Default;
			if (p.Type == ParamType::Vector)
				out << YAML::Key << "Vector" << YAML::Value << YAML::Flow << YAML::BeginSeq << p.DefaultVector.x << p.DefaultVector.y << p.DefaultVector.z << YAML::EndSeq;
			out << YAML::EndMap;
		}
		out << YAML::EndSeq;
		out << YAML::Key << "NodeGraph" << YAML::Value;
		d.Root->Serialize(out);
		out << YAML::EndMap;
		return out.c_str();
	}

	bool AnimGraphAsset::FromText(const std::string& text) {
		YAML::Node data;
		try { data = YAML::Load(text); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("AnimGraphAsset: {0}", e.what()); return false; }
		AnimGraph legacy;
		if (auto h = data["AnimGraph"]) { uint64_t id = 0; ReadField(h, "ID", id); if (id) SetID(UUID(id)); }
		if (auto ps = data["Parameters"]; ps && ps.IsSequence())
			for (const auto& pn : ps) {
				GraphParameter p;
				ReadField(pn, "Name", p.Name); ReadField(pn, "Type", p.Type); ReadField(pn, "Default", p.Default);
				if (const YAML::Node v = pn["Vector"]; v && v.IsSequence() && v.size() == 3) {
					try { p.DefaultVector = { v[0].as<float>(), v[1].as<float>(), v[2].as<float>() }; } catch (const YAML::Exception&) {}
				}
				legacy.Parameters.push_back(p);
			}
		if (auto graph = data["NodeGraph"]) {
			AnimGraphDocument d;
			d.Parameters = legacy.Parameters;
			try { d.Root->Deserialize(graph); }
			catch (const YAML::Exception& e) { LNX_LOG_ERROR("AnimGraphAsset: {0}", e.what()); return false; }
			m_Doc = std::make_shared<AnimGraphDocument>(std::move(d));
			m_Legacy = false;
		}
		else {
			// The layered format: read it and turn it into nodes
			if (auto ls = data["Layers"]; ls && ls.IsSequence()) {
				for (const auto& ln : ls) {
					GraphLayer l;
					ReadField(ln, "Name", l.Name); ReadField(ln, "Entry", l.Entry); ReadField(ln, "Weight", l.Weight); ReadField(ln, "WeightParam", l.WeightParam);
					ReadField(ln, "MaskBone", l.MaskBone); ReadField(ln, "Additive", l.Additive);
					if (auto ss = ln["States"]; ss && ss.IsSequence())
						for (const auto& sn : ss) {
							GraphState st;
							ReadField(sn, "Name", st.Name); ReadField(sn, "Speed", st.Speed); ReadField(sn, "SpeedParam", st.SpeedParam); GetVec2(sn, "Position", st.EditorPosition);
							if (auto m = sn["Motion"]) ReadMotion(m, st.M);
							if (auto ns = sn["Notifies"]; ns && ns.IsSequence())
								for (const auto& nn : ns) { Notify n; ReadField(nn, "Name", n.Name); ReadField(nn, "Time", n.Time); st.Notifies.push_back(n); }
							l.States.push_back(std::move(st));
						}
					if (auto ts = ln["Transitions"]; ts && ts.IsSequence())
						for (const auto& tn : ts) {
							Transition t;
							ReadField(tn, "From", t.From); ReadField(tn, "To", t.To); ReadField(tn, "Condition", t.Condition);
							ReadField(tn, "HasExitTime", t.HasExitTime); ReadField(tn, "ExitTime", t.ExitTime); ReadField(tn, "Duration", t.Duration);
							ReadField(tn, "Curve", t.Curve); ReadField(tn, "CanInterrupt", t.CanInterrupt); ReadField(tn, "ToSelf", t.ToSelf);
							if (auto c = tn["CustomCurve"]) Yaml::Read(c, t.CustomCurve);
							l.Transitions.push_back(std::move(t));
						}
					legacy.Layers.push_back(std::move(l));
				}
			}
			m_Doc = std::make_shared<AnimGraphDocument>(ConvertLegacy(legacy));
			m_Legacy = true;
		}
		m_ParamVersion++;
		return true;
	}

	bool AnimGraphAsset::SaveToFile(const std::filesystem::path& path) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		{
			std::ofstream fout(path);
			if (!fout) { LNX_LOG_ERROR("AnimGraphAsset: cannot write {0}", path.string()); return false; }
			fout << ToText();
		}
		m_FilePath = path;
		ClearDirty();
		return true;
	}

	Ref<AnimGraphAsset> AnimGraphAsset::LoadFromFile(const std::filesystem::path& path) {
		std::ifstream in(path);
		if (!in) { LNX_LOG_ERROR("AnimGraphAsset: cannot read {0}", path.string()); return nullptr; }
		std::stringstream text;
		text << in.rdbuf();
		auto asset = CreateRef<AnimGraphAsset>(path.stem().string());
		asset->m_FilePath = path;
		if (!asset->FromText(text.str())) return nullptr;
		asset->ClearDirty();
		asset->SetLoaded(true);
		return asset;
	}

	bool AnimGraphAsset::Save(const Ref<AnimGraphAsset>& asset) {
		if (!asset || asset->GetPath().empty()) return false;
		if (!asset->SaveToFile(asset->GetPath())) return false;
		s_Cache.Saved(asset->GetPath(), asset);
		return true;
	}

	void AnimGraphAsset::Forget(const std::filesystem::path& path) { s_Cache.Forget(path); }

	Ref<AnimGraphAsset> AnimGraphAsset::GetOrLoad(const std::filesystem::path& path) {
		return s_Cache.Get(path, [](const std::filesystem::path& p) { return LoadFromFile(p); },
			[](const AnimGraphAsset& a) { return a.IsDirty(); });
	}
}
