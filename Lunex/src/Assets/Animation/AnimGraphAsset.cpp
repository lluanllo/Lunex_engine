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

		void WriteMotion(YAML::Emitter& out, const Motion& m) {
			out << YAML::BeginMap;
			out << YAML::Key << "Type" << YAML::Value << int(m.Type);
			if (!m.Clip.empty()) out << YAML::Key << "Clip" << YAML::Value << m.Clip;
			out << YAML::Key << "Loop" << YAML::Value << m.Loop;
			if (!m.ParamX.empty()) out << YAML::Key << "ParamX" << YAML::Value << m.ParamX;
			if (!m.ParamY.empty()) out << YAML::Key << "ParamY" << YAML::Value << m.ParamY;
			if (!m.Samples.empty()) {
				out << YAML::Key << "Samples" << YAML::Value << YAML::BeginSeq;
				for (const auto& s : m.Samples)
					out << YAML::Flow << YAML::BeginMap << YAML::Key << "Clip" << YAML::Value << s.Clip
						<< YAML::Key << "Position" << YAML::Value << YAML::Flow << YAML::BeginSeq << s.Position.x << s.Position.y << YAML::EndSeq
						<< YAML::Key << "Speed" << YAML::Value << s.Speed << YAML::EndMap;
				out << YAML::EndSeq;
			}
			out << YAML::EndMap;
		}
		void ReadMotion(const YAML::Node& n, Motion& m) {
			ReadField(n, "Type", m.Type); ReadField(n, "Clip", m.Clip); ReadField(n, "Loop", m.Loop); ReadField(n, "ParamX", m.ParamX); ReadField(n, "ParamY", m.ParamY);
			if (const YAML::Node ss = n["Samples"]; ss && ss.IsSequence())
				for (const auto& sn : ss) { MotionSample s; ReadField(sn, "Clip", s.Clip); GetVec2(sn, "Position", s.Position); ReadField(sn, "Speed", s.Speed); m.Samples.push_back(s); }
		}
	}

	AnimGraphAsset::AnimGraphAsset() : Asset("New Anim Graph"), m_Version(s_NextVersion++) {}
	AnimGraphAsset::AnimGraphAsset(const std::string& name) : Asset(name), m_Version(s_NextVersion++) {}

	void AnimGraphAsset::Set(AnimGraph graph) {
		m_Graph = std::make_shared<const AnimGraph>(std::move(graph));
		m_Version = s_NextVersion++;
		MarkDirty();
	}

	std::string AnimGraphAsset::ToText() const {
		const AnimGraph& g = *m_Graph;
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "AnimGraph" << YAML::Value << YAML::BeginMap << YAML::Key << "ID" << YAML::Value << static_cast<uint64_t>(m_ID) << YAML::EndMap;
		out << YAML::Key << "Parameters" << YAML::Value << YAML::BeginSeq;
		for (const auto& p : g.Parameters)
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << p.Name << YAML::Key << "Type" << YAML::Value << int(p.Type)
				<< YAML::Key << "Default" << YAML::Value << p.Default << YAML::EndMap;
		out << YAML::EndSeq;
		out << YAML::Key << "Layers" << YAML::Value << YAML::BeginSeq;
		for (const auto& l : g.Layers) {
			out << YAML::BeginMap;
			out << YAML::Key << "Name" << YAML::Value << l.Name;
			out << YAML::Key << "Entry" << YAML::Value << l.Entry;
			out << YAML::Key << "Weight" << YAML::Value << l.Weight;
			if (!l.WeightParam.empty()) out << YAML::Key << "WeightParam" << YAML::Value << l.WeightParam;
			if (!l.MaskBone.empty()) out << YAML::Key << "MaskBone" << YAML::Value << l.MaskBone;
			out << YAML::Key << "Additive" << YAML::Value << l.Additive;
			out << YAML::Key << "States" << YAML::Value << YAML::BeginSeq;
			for (const auto& s : l.States) {
				out << YAML::BeginMap;
				out << YAML::Key << "Name" << YAML::Value << s.Name;
				out << YAML::Key << "Motion" << YAML::Value; WriteMotion(out, s.M);
				out << YAML::Key << "Speed" << YAML::Value << s.Speed;
				if (!s.SpeedParam.empty()) out << YAML::Key << "SpeedParam" << YAML::Value << s.SpeedParam;
				out << YAML::Key << "Position" << YAML::Value << YAML::Flow << YAML::BeginSeq << s.EditorPosition.x << s.EditorPosition.y << YAML::EndSeq;
				if (!s.Notifies.empty()) {
					out << YAML::Key << "Notifies" << YAML::Value << YAML::BeginSeq;
					for (const auto& n : s.Notifies) out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << n.Name << YAML::Key << "Time" << YAML::Value << n.Time << YAML::EndMap;
					out << YAML::EndSeq;
				}
				out << YAML::EndMap;
			}
			out << YAML::EndSeq;
			out << YAML::Key << "Transitions" << YAML::Value << YAML::BeginSeq;
			for (const auto& t : l.Transitions) {
				out << YAML::BeginMap;
				out << YAML::Key << "From" << YAML::Value << t.From << YAML::Key << "To" << YAML::Value << t.To;
				out << YAML::Key << "Condition" << YAML::Value << t.Condition;
				out << YAML::Key << "HasExitTime" << YAML::Value << t.HasExitTime << YAML::Key << "ExitTime" << YAML::Value << t.ExitTime;
				out << YAML::Key << "Duration" << YAML::Value << t.Duration << YAML::Key << "Curve" << YAML::Value << int(t.Curve);
				out << YAML::Key << "CanInterrupt" << YAML::Value << t.CanInterrupt << YAML::Key << "ToSelf" << YAML::Value << t.ToSelf;
				if (t.Curve == BlendCurve::Custom) { out << YAML::Key << "CustomCurve" << YAML::Value; Yaml::Write(out, t.CustomCurve); }
				out << YAML::EndMap;
			}
			out << YAML::EndSeq;
			out << YAML::EndMap;
		}
		out << YAML::EndSeq;
		out << YAML::EndMap;
		return out.c_str();
	}

	bool AnimGraphAsset::FromText(const std::string& text) {
		YAML::Node data;
		try { data = YAML::Load(text); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("AnimGraphAsset: {0}", e.what()); return false; }
		AnimGraph g;
		if (auto h = data["AnimGraph"]) { uint64_t id = 0; ReadField(h, "ID", id); if (id) SetID(UUID(id)); }
		if (auto ps = data["Parameters"]; ps && ps.IsSequence())
			for (const auto& pn : ps) { GraphParameter p; ReadField(pn, "Name", p.Name); ReadField(pn, "Type", p.Type); ReadField(pn, "Default", p.Default); g.Parameters.push_back(p); }
		if (auto ls = data["Layers"]; ls && ls.IsSequence()) {
			for (const auto& ln : ls) {
				GraphLayer l;
				ReadField(ln, "Name", l.Name); ReadField(ln, "Entry", l.Entry); ReadField(ln, "Weight", l.Weight); ReadField(ln, "WeightParam", l.WeightParam);
				ReadField(ln, "MaskBone", l.MaskBone); ReadField(ln, "Additive", l.Additive);
				if (auto ss = ln["States"]; ss && ss.IsSequence())
					for (const auto& sn : ss) {
						GraphState s;
						ReadField(sn, "Name", s.Name); ReadField(sn, "Speed", s.Speed); ReadField(sn, "SpeedParam", s.SpeedParam); GetVec2(sn, "Position", s.EditorPosition);
						if (auto m = sn["Motion"]) ReadMotion(m, s.M);
						if (auto ns = sn["Notifies"]; ns && ns.IsSequence())
							for (const auto& nn : ns) { Notify n; ReadField(nn, "Name", n.Name); ReadField(nn, "Time", n.Time); s.Notifies.push_back(n); }
						l.States.push_back(std::move(s));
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
				g.Layers.push_back(std::move(l));
			}
		}
		m_Graph = std::make_shared<const AnimGraph>(std::move(g));
		m_Version = s_NextVersion++;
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

	Ref<AnimGraphAsset> AnimGraphAsset::GetOrLoad(const std::filesystem::path& path) {
		return s_Cache.Get(path, [](const std::filesystem::path& p) { return LoadFromFile(p); },
			[](const AnimGraphAsset& a) { return a.IsDirty(); });
	}

	AnimGraph AnimGraphAsset::FromClips(const std::vector<std::string>& clips) {
		AnimGraph g;
		g.Parameters.push_back({ "clip", ParamType::Int, 0.0f });
		GraphLayer l;
		for (size_t i = 0; i < clips.size(); i++) {
			GraphState s;
			s.Name = clips[i];
			s.M.Clip = clips[i];
			s.EditorPosition = { 250.0f * float(i % 4), 150.0f * float(i / 4) };
			l.States.push_back(s);
			Transition t;
			t.From = -1;
			t.To = int(i);
			t.Condition = "clip == " + std::to_string(i);
			t.Duration = 0.25f;
			l.Transitions.push_back(t);
		}
		g.Layers.push_back(std::move(l));
		return g;
	}
}
