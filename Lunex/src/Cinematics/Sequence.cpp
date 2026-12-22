#include "stpch.h"
#include "Sequence.h"

#include "Animation/Serialization/AnimYaml.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <fstream>
#include <unordered_map>

namespace Lunex::Cinematics {

	namespace {
		const char* kTypes[] = { "Property", "Camera", "Animation", "Audio", "Event", "Subtitle" };

		TrackType TypeFromName(const std::string& name) {
			for (int i = 0; i < 6; i++) if (name == kTypes[i]) return static_cast<TrackType>(i);
			return TrackType::Property;
		}

		template<typename T>
		void WriteIf(YAML::Emitter& out, const char* key, const T& value, const T& usual) {
			if (value != usual) out << YAML::Key << key << YAML::Value << value;
		}

		void WriteSection(YAML::Emitter& out, const Section& s) {
			const Section usual;
			out << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "ID" << YAML::Value << s.ID << YAML::Key << "Start" << YAML::Value << s.Start << YAML::Key << "End" << YAML::Value << s.End;
			WriteIf(out, "BlendIn", s.BlendIn, usual.BlendIn);
			WriteIf(out, "BlendOut", s.BlendOut, usual.BlendOut);
			WriteIf(out, "Camera", s.Camera, usual.Camera);
			WriteIf(out, "Asset", s.Asset, usual.Asset);
			WriteIf(out, "Text", s.Text, usual.Text);
			WriteIf(out, "Speaker", s.Speaker, usual.Speaker);
			if (s.Value != usual.Value) out << YAML::Key << "Value" << YAML::Value << YAML::Flow << YAML::BeginSeq << s.Value.x << s.Value.y << s.Value.z << s.Value.w << YAML::EndSeq;
			WriteIf(out, "Offset", s.Offset, usual.Offset);
			WriteIf(out, "Rate", s.Rate, usual.Rate);
			WriteIf(out, "Volume", s.Volume, usual.Volume);
			WriteIf(out, "Loop", s.Loop, usual.Loop);
			WriteIf(out, "Everyone", s.Everyone, usual.Everyone);
			WriteIf(out, "Always", s.Always, usual.Always);
			out << YAML::EndMap;
		}

		Section ReadSection(const YAML::Node& n) {
			Section s;
			s.ID = n["ID"].as<uint32_t>(0);
			s.Start = n["Start"].as<float>(s.Start);
			s.End = std::max(n["End"].as<float>(s.End), s.Start);
			s.BlendIn = n["BlendIn"].as<float>(s.BlendIn);
			s.BlendOut = n["BlendOut"].as<float>(s.BlendOut);
			s.Camera = n["Camera"].as<uint32_t>(s.Camera);
			s.Asset = n["Asset"].as<std::string>(s.Asset);
			s.Text = n["Text"].as<std::string>(s.Text);
			s.Speaker = n["Speaker"].as<std::string>(s.Speaker);
			if (const YAML::Node v = n["Value"]; v && v.IsSequence())
				for (size_t i = 0; i < v.size() && i < 4; i++) s.Value[static_cast<int>(i)] = v[i].as<float>(0.0f);
			s.Offset = n["Offset"].as<float>(s.Offset);
			s.Rate = n["Rate"].as<float>(s.Rate);
			s.Volume = n["Volume"].as<float>(s.Volume);
			s.Loop = n["Loop"].as<bool>(s.Loop);
			s.Everyone = n["Everyone"].as<bool>(s.Everyone);
			s.Always = n["Always"].as<bool>(s.Always);
			return s;
		}
	}

	const char* TrackTypeName(TrackType type) { return kTypes[static_cast<int>(type)]; }

	// ============================================================================
	// TRACKS
	// ============================================================================

	float Section::WeightAt(float frame) const {
		if (frame < Start || frame > End) return 0.0f;
		float w = 1.0f;
		if (BlendIn > 0.0f) w = std::min(w, (frame - Start) / BlendIn);
		if (BlendOut > 0.0f) w = std::min(w, (End - frame) / BlendOut);
		return std::clamp(w, 0.0f, 1.0f);
	}

	bool Track::HasKeys() const {
		for (const auto& curve : Curves) if (!curve.Keys.empty()) return true;
		return false;
	}

	void Track::SortSections() { std::stable_sort(Sections.begin(), Sections.end(), [](const Section& a, const Section& b) { return a.Start < b.Start; }); }

	Section* Track::Find(uint32_t section) {
		for (Section& s : Sections) if (s.ID == section) return &s;
		return nullptr;
	}

	const Section* Track::At(float frame) const {
		// (the last one that has started: where two meet, the second one rules)
		const Section* found = nullptr;
		for (const Section& s : Sections) if (frame >= s.Start && frame < s.End) found = &s;
		return found;
	}

	Binding* Sequence::FindBinding(uint32_t id) {
		for (Binding& b : Bindings) if (b.ID == id) return &b;
		return nullptr;
	}

	Binding* Sequence::FindBinding(const std::string& name) {
		for (Binding& b : Bindings) if (b.Name == name) return &b;
		return nullptr;
	}

	Binding& Sequence::AddBinding(const std::string& name, uint64_t entity) {
		for (Binding& b : Bindings) if (entity && b.Entity == entity) return b;
		Bindings.push_back({ NewID(), name, entity });
		return Bindings.back();
	}

	void Sequence::RemoveBinding(uint32_t id) {
		std::erase_if(Tracks, [id](const Track& t) { return t.Binding == id && id != 0; });
		std::erase_if(Bindings, [id](const Binding& b) { return b.ID == id; });
		for (Track& t : Tracks) for (Section& s : t.Sections) if (s.Camera == id) s.Camera = 0;
	}

	Track* Sequence::FindTrack(uint32_t id) {
		for (Track& t : Tracks) if (t.ID == id) return &t;
		return nullptr;
	}

	Track* Sequence::FindTrack(uint32_t binding, const std::string& property, const std::string& param) {
		for (Track& t : Tracks) if (t.Type == TrackType::Property && t.Binding == binding && t.Property == property && t.Param == param) return &t;
		return nullptr;
	}

	Track* Sequence::FindTrack(uint32_t binding, TrackType type) {
		for (Track& t : Tracks) if (t.Type == type && t.Binding == binding) return &t;
		return nullptr;
	}

	Track& Sequence::AddTrack(uint32_t binding, TrackType type, const std::string& property, const std::string& param) {
		Track t;
		t.ID = NewID();
		t.Type = type;
		t.Binding = binding;
		t.Property = property;
		t.Param = param;
		Tracks.push_back(std::move(t));
		return Tracks.back();
	}

	void Sequence::RemoveTrack(uint32_t id) { std::erase_if(Tracks, [id](const Track& t) { return t.ID == id; }); }

	Section& Sequence::AddSection(Track& track, float start, float end) {
		Section s;
		s.ID = NewID();
		s.Start = start;
		s.End = std::max(end, start);
		const uint32_t id = s.ID;
		track.Sections.push_back(std::move(s));
		track.SortSections();
		return *track.Find(id);
	}

	void Sequence::SetKey(Track& track, int channel, float frame, float value, bool steps, Anim::Interpolation interpolation) {
		if (channel < 0) return;
		if (track.Curves.size() <= static_cast<size_t>(channel)) track.Curves.resize(static_cast<size_t>(channel) + 1);
		Anim::FCurve& curve = track.Curves[static_cast<size_t>(channel)];
		bool exact = false;
		const int at = Anim::FCurve::FindKey(curve.Keys, frame, exact);
		if (exact) {   // the key it has, with its interpolation
			Anim::Keyframe& key = curve.Keys[static_cast<size_t>(at)];
			const float move = value - key.Co.y;
			key.Co.y = value;
			key.HandleLeft.y += move;
			key.HandleRight.y += move;
		}
		else curve.InsertKey(frame, value, steps ? Anim::Interpolation::Constant : interpolation);
		curve.RecalculateHandles();
	}

	// ============================================================================
	// FILES
	// ============================================================================

	std::string Sequence::ToText() const {
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Sequence" << YAML::Value << Name;
		out << YAML::Key << "FrameRate" << YAML::Value << FrameRate << YAML::Key << "Length" << YAML::Value << Length;
		out << YAML::Key << "Bindings" << YAML::Value << YAML::BeginSeq;
		for (const Binding& b : Bindings)
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "ID" << YAML::Value << b.ID << YAML::Key << "Name" << YAML::Value << b.Name
				<< YAML::Key << "Entity" << YAML::Value << b.Entity << YAML::EndMap;
		out << YAML::EndSeq;
		out << YAML::Key << "Tracks" << YAML::Value << YAML::BeginSeq;
		for (const Track& t : Tracks) {
			out << YAML::BeginMap;
			out << YAML::Key << "ID" << YAML::Value << t.ID << YAML::Key << "Type" << YAML::Value << TrackTypeName(t.Type);
			WriteIf(out, "Binding", t.Binding, 0u);
			WriteIf(out, "Property", t.Property, std::string());
			WriteIf(out, "Param", t.Param, std::string());
			WriteIf(out, "Muted", t.Muted, false);
			if (!t.Curves.empty()) {
				out << YAML::Key << "Curves" << YAML::Value << YAML::BeginSeq;
				for (const auto& curve : t.Curves) Anim::Yaml::Write(out, curve);
				out << YAML::EndSeq;
			}
			if (!t.Sections.empty()) {
				out << YAML::Key << "Sections" << YAML::Value << YAML::BeginSeq;
				for (const Section& s : t.Sections) WriteSection(out, s);
				out << YAML::EndSeq;
			}
			out << YAML::EndMap;
		}
		out << YAML::EndSeq << YAML::EndMap;
		return out.c_str();
	}

	void Sequence::FromText(const std::string& text) {
		try {
			const YAML::Node data = YAML::Load(text);
			Sequence read;
			read.FrameRate = std::max(data["FrameRate"].as<float>(30.0f), 1.0f);
			read.Length = std::max(data["Length"].as<float>(150.0f), 1.0f);
			uint32_t last = 0;
			for (const YAML::Node& n : data["Bindings"]) {
				read.Bindings.push_back({ n["ID"].as<uint32_t>(0), n["Name"].as<std::string>(""), n["Entity"].as<uint64_t>(0) });
				last = std::max(last, read.Bindings.back().ID);
			}
			for (const YAML::Node& n : data["Tracks"]) {
				Track t;
				t.ID = n["ID"].as<uint32_t>(0);
				t.Type = TypeFromName(n["Type"].as<std::string>("Property"));
				t.Binding = n["Binding"].as<uint32_t>(0);
				t.Property = n["Property"].as<std::string>("");
				t.Param = n["Param"].as<std::string>("");
				t.Muted = n["Muted"].as<bool>(false);
				for (const YAML::Node& c : n["Curves"]) {
					Anim::FCurve curve;
					Anim::Yaml::Read(c, curve);
					curve.RecalculateHandles();
					t.Curves.push_back(std::move(curve));
				}
				for (const YAML::Node& s : n["Sections"]) {
					t.Sections.push_back(ReadSection(s));
					last = std::max(last, t.Sections.back().ID);
				}
				t.SortSections();
				last = std::max(last, t.ID);
				read.Tracks.push_back(std::move(t));
			}
			Name = data["Sequence"].as<std::string>(Name);
			FrameRate = read.FrameRate;
			Length = read.Length;
			Bindings = std::move(read.Bindings);
			Tracks = std::move(read.Tracks);
			m_NextID = std::max(m_NextID, last + 1);
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Sequence: {0}", e.what()); }
	}

	bool Sequence::Save() {
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path);
		if (!file) return false;
		file << ToText();
		file.close();
		if (!file) return false;
		m_LoadedTime = std::filesystem::last_write_time(Path, ec);   // (what is in the cache is this one)
		return true;
	}

	Ref<Sequence> Sequence::Load(const std::filesystem::path& path) {
		std::ifstream file(path);
		if (!file) { LNX_LOG_ERROR("Sequence: cannot open {0}", path.string()); return nullptr; }
		std::stringstream text;
		text << file.rdbuf();
		auto sequence = CreateRef<Sequence>();
		sequence->Path = path;
		sequence->Name = path.stem().string();
		sequence->FromText(text.str());
		std::error_code ec;
		sequence->m_LoadedTime = std::filesystem::last_write_time(path, ec);
		return sequence;
	}

	Ref<Sequence> Sequence::GetOrLoad(const std::filesystem::path& path) {
		static std::unordered_map<std::string, Ref<Sequence>> cache;
		std::error_code ec;
		if (path.empty() || !std::filesystem::is_regular_file(path, ec)) return nullptr;
		const std::filesystem::path real = std::filesystem::weakly_canonical(path, ec);
		const auto time = std::filesystem::last_write_time(real, ec);
		Ref<Sequence>& cached = cache[real.string()];
		if (cached && (ec || cached->m_LoadedTime == time)) return cached;
		if (auto read = Load(real)) cached = read;
		return cached;
	}

	Ref<Sequence> Sequence::CreateNew(const std::filesystem::path& path) {
		auto sequence = CreateRef<Sequence>();
		sequence->Path = path;
		sequence->Name = path.stem().string();
		return sequence->Save() ? GetOrLoad(path) : nullptr;
	}

}
