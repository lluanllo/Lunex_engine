#include "stpch.h"
#include "AudioAsset.h"
#include "SynthSounds.h"
#include "SoundGraph.h"

#include "Project/Project.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#define NOMINMAX
#include <miniaudio.h>

#ifdef _WIN32
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#endif

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <mutex>
#include <random>

// miniaudio takes wide paths on Windows (any language in the name), narrow UTF-8 ones elsewhere
#ifdef _WIN32
#define LNX_MA_DECODER_INIT_FILE ma_decoder_init_file_w
#else
#define LNX_MA_DECODER_INIT_FILE ma_decoder_init_file
#endif

namespace Lunex {

	// ============================================================================
	// ASSET
	// ============================================================================

	namespace {
		std::string Lower(std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }

		std::mt19937& Rng() { static std::mt19937 rng{ std::random_device{}() }; return rng; }
	}

	const std::vector<std::string>& AudioAsset::Extensions() {
		static const std::vector<std::string> list = { ".wav", ".mp3", ".flac", ".ogg", ".oga", ".opus", ".aif", ".aiff", ".aifc", ".au", ".snd",
			".aac", ".m4a", ".mp4", ".m4b", ".wma", ".ac3", ".ec3", ".3gp", ".amr", ".webm", ".mka" };
		return list;
	}

	bool AudioAsset::IsAudioFile(const std::string& extension) {
		const std::string e = Lower(extension);
		return std::find(Extensions().begin(), Extensions().end(), e) != Extensions().end();
	}

	std::filesystem::path AudioAsset::Resolve(const std::string& stored) {
		return Project::ResolveAssetPath(stored);
	}

	std::string AudioAsset::MakeRelative(const std::filesystem::path& path) {
		if (Project::GetActive()) {
			std::error_code ec;
			auto rel = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
			if (!ec && !rel.empty() && *rel.begin() != "..") return rel.generic_string();
		}
		return path.generic_string();
	}

	float AudioAsset::Modulation::Map(float value) const {
		const float range = InMax - InMin;
		const float t = std::abs(range) > 1e-6f ? std::clamp((value - InMin) / range, 0.0f, 1.0f) : (value >= InMax ? 1.0f : 0.0f);
		return OutMin + (OutMax - OutMin) * t;
	}

	int AudioAsset::PickClip(const std::string& switchValue) {
		// The clips that can play: those of the switch, else those without one, else all
		std::vector<int> pool;
		if (!SwitchGroup.empty()) {
			for (int i = 0; i < static_cast<int>(Clips.size()); i++) if (!switchValue.empty() && Clips[i].Switch == switchValue) pool.push_back(i);
			if (pool.empty()) for (int i = 0; i < static_cast<int>(Clips.size()); i++) if (Clips[i].Switch.empty()) pool.push_back(i);
		}
		if (pool.empty()) for (int i = 0; i < static_cast<int>(Clips.size()); i++) pool.push_back(i);
		const int count = static_cast<int>(pool.size());
		if (count == 0) return -1;
		if (count == 1) return m_Last = pool[0];
		const auto in = [&](int clip) { return std::find(pool.begin(), pool.end(), clip) != pool.end(); };
		switch (Mode) {
			case PlayMode::Sequence: {
				const auto it = std::find(pool.begin(), pool.end(), m_Last);
				return m_Last = it == pool.end() || it + 1 == pool.end() ? pool[0] : *(it + 1);
			}
			case PlayMode::Shuffle: {
				if (m_Bag.empty() || !std::all_of(m_Bag.begin(), m_Bag.end(), in)) {
					m_Bag = pool;
					std::shuffle(m_Bag.begin(), m_Bag.end(), Rng());
					if (m_Bag.back() == m_Last) std::swap(m_Bag.front(), m_Bag.back());   // not twice in a row
				}
				m_Last = m_Bag.back();
				m_Bag.pop_back();
				return m_Last;
			}
			default: {
				float total = 0.0f;
				for (int i : pool) total += std::max(Clips[i].Weight, 0.0f);
				if (total <= 0.0f) return m_Last = pool[0];
				float r = std::uniform_real_distribution<float>(0.0f, total)(Rng());
				for (int i : pool) {
					r -= std::max(Clips[i].Weight, 0.0f);
					if (r <= 0.0f) return m_Last = i;
				}
				return m_Last = pool.back();
			}
		}
	}

#define LNX_AUDIO_FIELDS(F) F(Volume) F(VolumeRandom) F(Pitch) F(PitchRandom) F(Loop) F(Stream) F(FadeIn) F(FadeOut) F(Delay) F(Priority) F(MaxInstances) F(Bus)
#define LNX_AUDIO_SPATIAL(F) F(Enabled) F(MinDistance) F(MaxDistance) F(RolloffFactor) F(Doppler) F(ConeInner) F(ConeOuter) F(ConeOuterGain) F(Occlusion)

	void WriteSpatial(YAML::Emitter& out, const AudioSpatial& spatial) {
		out << YAML::Key << "Rolloff" << YAML::Value << static_cast<int>(spatial.Rolloff);
#define LNX_EMIT(name) out << YAML::Key << #name << YAML::Value << spatial.name;
		LNX_AUDIO_SPATIAL(LNX_EMIT)
#undef LNX_EMIT
	}

	void ReadSpatial(const YAML::Node& node, AudioSpatial& spatial) {
		spatial.Rolloff = static_cast<AudioRolloff>(node["Rolloff"].as<int>(0));
#define LNX_READ(name) if (node[#name]) spatial.name = node[#name].as<std::decay_t<decltype(spatial.name)>>(spatial.name);
		LNX_AUDIO_SPATIAL(LNX_READ)
#undef LNX_READ
	}

	std::shared_ptr<Sound::Program> AudioAsset::GetProgram() const {
		if (!Nodes) return nullptr;
		if (!m_Program || m_ProgramVersion != Nodes->GetVersion()) {
			auto program = Sound::Compile(*Nodes);
			// Whose turn it is goes on
			if (m_Program && m_Program->SameShape(*program)) program->Turns = m_Program->Turns;
			m_Program = std::move(program);
			m_ProgramVersion = Nodes->GetVersion();
		}
		return m_Program;
	}

	std::string AudioAsset::FirstFile() const {
		if (const auto program = GetProgram()) return program->Files.empty() ? std::string() : program->Files.front();
		return Clips.empty() ? std::string() : Clips.front().Path;
	}

	void AudioAsset::MakeGraph() {
		using namespace Graph;
		Nodes = Sound::CreateGraph();
		NodeGraph& g = *Nodes;
		const auto link = [&g](ID from, ID to, const std::string& input) {
			const Node* a = g.FindNode(from);
			const Node* b = g.FindNode(to);
			const Pin* pin = b ? b->FindInput(input) : nullptr;
			if (a && pin) g.Connect(a->Outputs[0].PinID, pin->PinID);
		};
		const auto number = [&g](ID node, const char* input, float value) { if (Pin* p = g.FindNode(node)->FindInput(input)) p->DefaultValue.x = value; };
		// One of these clips, in the order of the asset
		const auto choose = [&](const std::vector<const Clip*>& clips, float y) -> ID {
			std::vector<ID> nodes;
			for (size_t i = 0; i < clips.size() && i < 12; i++) {
				Node* n = g.AddNode(Sound::ClipType, { -420.0f, y + static_cast<float>(i) * 300.0f });
				n->Properties["File"] = clips[i]->Path;
				n->Properties["From"] = std::to_string(clips[i]->Slice.From);
				n->Properties["To"] = std::to_string(clips[i]->Slice.To);
				nodes.push_back(n->NodeID);
				number(nodes.back(), "Volume", clips[i]->Volume);
			}
			if (nodes.size() < 2) return nodes.empty() ? 0 : nodes[0];
			Node* random = g.AddNode("Sound.Random", { -140.0f, y });
			const ID id = random->NodeID;
			random->Properties["Order"] = Mode == PlayMode::Shuffle ? "No repeats" : Mode == PlayMode::Sequence ? "In order" : "Random";
			random->Properties["Inputs"] = std::to_string(nodes.size());
			g.SyncSockets(*random);
			for (size_t i = 0; i < nodes.size(); i++) {
				link(nodes[i], id, "Sound " + std::to_string(i + 1));
				number(id, ("Chance " + std::to_string(i + 1)).c_str(), std::clamp(clips[i]->Weight, 0.0f, 1.0f));
			}
			return id;
		};
		ID last = 0;
		if (SwitchGroup.empty()) {
			std::vector<const Clip*> all;
			for (const Clip& c : Clips) all.push_back(&c);
			last = choose(all, 0.0f);
		}
		else {
			std::vector<std::string> cases;
			for (const Clip& c : Clips) if (!c.Switch.empty() && std::find(cases.begin(), cases.end(), c.Switch) == cases.end()) cases.push_back(c.Switch);
			Node* sw = g.AddNode("Sound.Switch", { 80.0f, 0.0f });
			last = sw->NodeID;
			sw->Properties["Inputs"] = std::to_string(std::clamp<size_t>(cases.size(), 2, 12));
			g.SyncSockets(*sw);
			g.FindNode(last)->FindInput("Group")->StringValue = SwitchGroup;
			float y = 0.0f;
			for (size_t i = 0; i <= cases.size() && i <= 12; i++) {
				const std::string name = i ? cases[i - 1] : std::string();
				std::vector<const Clip*> some;
				for (const Clip& c : Clips) if (c.Switch == name) some.push_back(&c);
				const ID from = choose(some, y);
				y += static_cast<float>(some.size()) * 300.0f;
				if (!from) continue;
				if (i) g.FindNode(last)->FindInput("Case " + std::to_string(i))->StringValue = name;
				link(from, last, i ? "Sound " + std::to_string(i) : "Any other");
			}
		}
		// What followed a game parameter
		float x = 300.0f;
		for (const Modulation& m : Modulations) {
			const ID parameter = g.AddNode("Sound.Parameter", { x - 380.0f, -330.0f })->NodeID, map = g.AddNode("Sound.MapRange", { x - 190.0f, -330.0f })->NodeID, adjust = g.AddNode("Sound.Adjust", { x, 0.0f })->NodeID;
			g.FindNode(parameter)->FindInput("Name")->StringValue = m.Parameter;
			number(map, "From Min", m.InMin); number(map, "From Max", m.InMax); number(map, "To Min", m.OutMin); number(map, "To Max", m.OutMax);
			link(parameter, map, "Value");
			link(map, adjust, m.What == Modulation::Target::Pitch ? "Pitch" : "Volume");
			if (last) link(last, adjust, "Sound");
			last = adjust;
			x += 240.0f;
		}
		Node* output = g.FindNodeByType(Sound::OutputType);
		output->Position = { x, 0.0f };
		if (last) link(last, output->NodeID, "Sound");
		Modulations.clear();
		g.Touch();
	}

	std::string AudioAsset::ToText() const {
		YAML::Emitter out;
		out << YAML::BeginMap << YAML::Key << "Audio" << YAML::BeginMap;
		out << YAML::Key << "Version" << YAML::Value << 1;
		out << YAML::Key << "Mode" << YAML::Value << static_cast<int>(Mode);
#define LNX_EMIT(name) out << YAML::Key << #name << YAML::Value << name;
		LNX_AUDIO_FIELDS(LNX_EMIT)
#undef LNX_EMIT
		if (!SwitchGroup.empty()) out << YAML::Key << "SwitchGroup" << YAML::Value << SwitchGroup;
		out << YAML::Key << "Clips" << YAML::BeginSeq;
		for (const Clip& c : Clips) {
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Path" << YAML::Value << c.Path << YAML::Key << "Weight" << YAML::Value << c.Weight << YAML::Key << "Volume" << YAML::Value << c.Volume;
			if (!c.Switch.empty()) out << YAML::Key << "Switch" << YAML::Value << c.Switch;
			if (!c.Slice.IsWhole()) out << YAML::Key << "From" << YAML::Value << c.Slice.From << YAML::Key << "To" << YAML::Value << c.Slice.To;
			out << YAML::EndMap;
		}
		out << YAML::EndSeq;
		if (!Modulations.empty()) {
			out << YAML::Key << "Modulations" << YAML::BeginSeq;
			for (const Modulation& m : Modulations)
				out << YAML::Flow << YAML::BeginMap << YAML::Key << "Parameter" << YAML::Value << m.Parameter << YAML::Key << "Target" << YAML::Value << static_cast<int>(m.What)
					<< YAML::Key << "InMin" << YAML::Value << m.InMin << YAML::Key << "InMax" << YAML::Value << m.InMax << YAML::Key << "OutMin" << YAML::Value << m.OutMin << YAML::Key << "OutMax" << YAML::Value << m.OutMax << YAML::EndMap;
			out << YAML::EndSeq;
		}
		if (!Attenuation.empty()) out << YAML::Key << "Attenuation" << YAML::Value << Attenuation;
		out << YAML::Key << "Spatial" << YAML::BeginMap;
		WriteSpatial(out, Spatial);
		out << YAML::EndMap;
		if (Nodes) {
			out << YAML::Key << "NodeGraph" << YAML::Value;
			Nodes->Serialize(out);
		}
		out << YAML::EndMap << YAML::EndMap;
		return out.c_str();
	}

	bool AudioAsset::FromText(const std::string& text) {
		try {
			const YAML::Node root = YAML::Load(text)["Audio"];
			if (!root) return false;
			Mode = static_cast<PlayMode>(root["Mode"].as<int>(0));
#define LNX_READ(name) if (root[#name]) name = root[#name].as<std::decay_t<decltype(name)>>(name);
			LNX_AUDIO_FIELDS(LNX_READ)
#undef LNX_READ
			SwitchGroup = root["SwitchGroup"].as<std::string>("");
			Clips.clear();
			for (const auto& c : root["Clips"]) Clips.push_back({ c["Path"].as<std::string>(""), c["Weight"].as<float>(1.0f), c["Volume"].as<float>(1.0f), c["Switch"].as<std::string>(""), { c["From"].as<float>(0.0f), c["To"].as<float>(0.0f) } });
			Modulations.clear();
			for (const auto& m : root["Modulations"]) {
				Modulation mod;
				mod.Parameter = m["Parameter"].as<std::string>("");
				mod.What = static_cast<Modulation::Target>(m["Target"].as<int>(0));
				mod.InMin = m["InMin"].as<float>(0.0f); mod.InMax = m["InMax"].as<float>(1.0f);
				mod.OutMin = m["OutMin"].as<float>(1.0f); mod.OutMax = m["OutMax"].as<float>(1.0f);
				if (!mod.Parameter.empty()) Modulations.push_back(mod);
			}
			if (const YAML::Node s = root["Spatial"]) ReadSpatial(s, Spatial);
			Attenuation = root["Attenuation"].as<std::string>("");
			// (the same object stays: the editor has it open)
			if (const YAML::Node graph = root["NodeGraph"]) {
				if (!Nodes) Nodes = std::make_shared<Graph::NodeGraph>(&Sound::Registry());
				if (Nodes->Deserialize(graph)) Nodes->SyncSocketsDeep();
			}
			else Nodes.reset();
			return true;
		}
		catch (const YAML::Exception& e) {
			LNX_LOG_ERROR("Audio asset {0}: {1}", Path.string(), e.what());
			return false;
		}
	}

	bool AudioAsset::Save() const {
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path, std::ios::trunc);
		if (!(file << ToText())) return false;
		file.close();
		m_Time = std::filesystem::last_write_time(Path, ec);   // what is here is what is there: it is not read again
		return true;
	}

	// (the sounds that the engine makes have no file: they never change)
	static std::filesystem::file_time_type WhenWritten(const std::filesystem::path& path, std::error_code& ec) {
		if (!SynthSounds::IsOne(path)) return std::filesystem::last_write_time(path, ec);
		ec.clear();
		return std::filesystem::file_time_type(std::chrono::seconds(1));
	}

	bool AudioAsset::Load() {
		std::error_code ec;
		m_Time = WhenWritten(Path, ec);
		if (ec) return false;
		Name = Path.stem().string();
		if (Lower(Path.extension().string()) != ".luaudio") {
			Clips = { { Path.string(), 1.0f, 1.0f } };
			return true;
		}
		std::ifstream in(Path);
		std::stringstream text;
		text << in.rdbuf();
		return FromText(text.str());
	}

	Ref<AudioAsset> AudioAsset::GetOrLoad(const std::filesystem::path& path) {
		if (path.empty()) return nullptr;
		static std::unordered_map<std::string, Ref<AudioAsset>> s_Cache;
		auto& cached = s_Cache[path.lexically_normal().generic_string()];
		std::error_code ec;
		const auto time = WhenWritten(path, ec);
		if (ec) { cached.reset(); return nullptr; }
		if (cached && cached->m_Time == time) return cached;
		// Edited outside: the same object is refreshed (whoever holds it sees the change)
		Ref<AudioAsset> asset = cached ? cached : CreateRef<AudioAsset>();
		asset->Path = path;
		if (!asset->Load()) return nullptr;
		return cached = asset;
	}

	Ref<AudioAsset> AudioAsset::CreateNew(const std::filesystem::path& path, const std::vector<std::string>& clips) {
		AudioAsset asset;
		asset.Path = path;
		asset.Name = path.stem().string();
		for (const std::string& c : clips) {
			asset.Clips.push_back({ MakeRelative(c), 1.0f, 1.0f });
			if (AudioDecoder::Duration(c) > 20.0f) asset.Stream = true;
		}
		if (asset.Stream) { asset.Loop = true; asset.Bus = "Music"; }
		if (!asset.Save()) return nullptr;
		return GetOrLoad(path);
	}

	// ============================================================================
	// DECODERS
	// ============================================================================

	namespace AudioDecoder {

		namespace {
			uint32_t BE32(const uint8_t* p) { return (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
			uint32_t BE16(const uint8_t* p) { return (p[0] << 8) | p[1]; }

			// Big / little endian integer or float PCM -> float
			bool ConvertPcm(const uint8_t* data, size_t bytes, int bits, bool isFloat, bool bigEndian, bool unsigned8, std::vector<float>& out) {
				const size_t step = static_cast<size_t>(bits) / 8;
				if (step == 0 || step > 8) return false;
				out.resize(bytes / step);
				for (size_t i = 0; i < out.size(); i++) {
					uint8_t b[8];
					for (size_t k = 0; k < step; k++) b[k] = data[i * step + (bigEndian ? step - 1 - k : k)];   // -> little endian
					float v = 0.0f;
					if (isFloat && bits == 32) { float f; std::memcpy(&f, b, 4); v = f; }
					else if (isFloat && bits == 64) { double d; std::memcpy(&d, b, 8); v = static_cast<float>(d); }
					else if (bits == 8) v = unsigned8 ? (b[0] - 128) / 128.0f : static_cast<int8_t>(b[0]) / 128.0f;
					else if (bits == 16) v = static_cast<int16_t>(b[0] | (b[1] << 8)) / 32768.0f;
					else if (bits == 24) v = static_cast<int32_t>((b[0] << 8) | (b[1] << 16) | (static_cast<uint32_t>(b[2]) << 24)) / 2147483648.0f;
					else if (bits == 32) { int32_t n; std::memcpy(&n, b, 4); v = static_cast<float>(n / 2147483648.0); }
					else return false;
					out[i] = v;
				}
				return true;
			}

			float ULawToFloat(uint8_t u) { u = ~u; const int t = (((u & 0x0F) << 3) + 0x84) << ((u & 0x70) >> 4); return ((u & 0x80) ? 0x84 - t : t - 0x84) / 32768.0f; }
			float ALawToFloat(uint8_t a) {
				a ^= 0x55;
				int t = (a & 0x0F) << 4;
				const int seg = (a & 0x70) >> 4;
				t += seg == 0 ? 8 : 0x108;
				if (seg > 1) t <<= seg - 1;
				return ((a & 0x80) ? t : -t) / 32768.0f;
			}

			std::shared_ptr<AudioPcm> DecodeAiff(const std::vector<uint8_t>& d) {
				if (d.size() < 12 || std::memcmp(d.data(), "FORM", 4) != 0) return nullptr;
				const bool aifc = std::memcmp(d.data() + 8, "AIFC", 4) == 0;
				if (!aifc && std::memcmp(d.data() + 8, "AIFF", 4) != 0) return nullptr;
				auto pcm = std::make_shared<AudioPcm>();
				int bits = 0;
				std::string codec = "NONE";
				const uint8_t* sound = nullptr;
				size_t soundBytes = 0;
				for (size_t at = 12; at + 8 <= d.size();) {
					const uint32_t size = BE32(&d[at + 4]);
					const uint8_t* body = &d[at] + 8;
					const size_t room = std::min<size_t>(size, d.size() - at - 8);
					if (std::memcmp(&d[at], "COMM", 4) == 0 && room >= 18) {
						pcm->Channels = BE16(body);
						bits = static_cast<int>(BE16(body + 6));
						// 80 bit extended sample rate
						const int exponent = static_cast<int>(BE16(body + 8) & 0x7FFF) - 16383;
						pcm->SampleRate = static_cast<uint32_t>(std::ldexp(static_cast<double>(BE32(body + 10)), exponent - 31) + 0.5);
						if (aifc && room >= 22) codec.assign(reinterpret_cast<const char*>(body + 18), 4);
					}
					else if (std::memcmp(&d[at], "SSND", 4) == 0 && room >= 8) {
						const uint32_t offset = BE32(body);
						if (8ull + offset <= room) { sound = body + 8 + offset; soundBytes = room - 8 - offset; }
					}
					at += 8ull + size + (size & 1);
				}
				if (!sound || pcm->Channels == 0 || pcm->SampleRate == 0) return nullptr;
				if (codec == "ulaw" || codec == "ULAW" || codec == "alaw" || codec == "ALAW") {
					pcm->Samples.resize(soundBytes);
					const bool u = codec[0] == 'u' || codec[0] == 'U';
					for (size_t i = 0; i < soundBytes; i++) pcm->Samples[i] = u ? ULawToFloat(sound[i]) : ALawToFloat(sound[i]);
				}
				else {
					const bool isFloat = codec == "fl32" || codec == "FL32" || codec == "fl64" || codec == "FL64";
					const bool little = codec == "sowt";
					if (isFloat) bits = codec[2] == '6' ? 64 : 32;
					else if (codec != "NONE" && codec != "sowt" && codec != "twos" && codec != "in24" && codec != "in32") return nullptr;
					if (!ConvertPcm(sound, soundBytes, (bits + 7) / 8 * 8, isFloat, !little, false, pcm->Samples)) return nullptr;
				}
				pcm->Frames = pcm->Samples.size() / pcm->Channels;
				return pcm;
			}

			std::shared_ptr<AudioPcm> DecodeAu(const std::vector<uint8_t>& d) {
				if (d.size() < 24 || std::memcmp(d.data(), ".snd", 4) != 0) return nullptr;
				const uint32_t offset = BE32(&d[4]), encoding = BE32(&d[12]);
				if (offset >= d.size()) return nullptr;
				auto pcm = std::make_shared<AudioPcm>();
				pcm->SampleRate = BE32(&d[16]);
				pcm->Channels = BE32(&d[20]);
				const uint8_t* body = d.data() + offset;
				const size_t bytes = d.size() - offset;
				if (pcm->Channels == 0 || pcm->SampleRate == 0) return nullptr;
				bool ok = true;
				switch (encoding) {
					case 1: case 27: pcm->Samples.resize(bytes); for (size_t i = 0; i < bytes; i++) pcm->Samples[i] = encoding == 1 ? ULawToFloat(body[i]) : ALawToFloat(body[i]); break;
					case 2: ok = ConvertPcm(body, bytes, 8, false, true, false, pcm->Samples); break;
					case 3: ok = ConvertPcm(body, bytes, 16, false, true, false, pcm->Samples); break;
					case 4: ok = ConvertPcm(body, bytes, 24, false, true, false, pcm->Samples); break;
					case 5: ok = ConvertPcm(body, bytes, 32, false, true, false, pcm->Samples); break;
					case 6: ok = ConvertPcm(body, bytes, 32, true, true, false, pcm->Samples); break;
					case 7: ok = ConvertPcm(body, bytes, 64, true, true, false, pcm->Samples); break;
					default: ok = false;
				}
				if (!ok) return nullptr;
				pcm->Frames = pcm->Samples.size() / pcm->Channels;
				return pcm;
			}

#ifdef _WIN32
			template<typename T> struct Com {
				T* P = nullptr;
				~Com() { if (P) P->Release(); }
				T** operator&() { return &P; }
				T* operator->() const { return P; }
				operator T*() const { return P; }
			};

			// Windows decodes Opus only inside Matroska: the packets of an Ogg file are wrapped again (WebM, in memory)
			std::vector<uint8_t> OggOpusToWebM(const std::vector<uint8_t>& ogg, uint32_t& preSkip) {
				std::vector<std::vector<uint8_t>> packets;
				std::vector<uint8_t> current;
				for (size_t at = 0; at + 27 <= ogg.size() && std::memcmp(&ogg[at], "OggS", 4) == 0;) {
					const uint8_t segments = ogg[at + 26];
					size_t body = at + 27 + segments;
					if (body > ogg.size()) break;
					for (uint8_t s = 0; s < segments; s++) {
						const uint8_t size = ogg[at + 27 + s];
						if (body + size > ogg.size()) return {};
						current.insert(current.end(), ogg.begin() + body, ogg.begin() + body + size);
						body += size;
						if (size < 255) { packets.push_back(std::move(current)); current.clear(); }
					}
					at = body;
				}
				if (packets.size() < 3 || packets[0].size() < 19 || std::memcmp(packets[0].data(), "OpusHead", 8) != 0) return {};
				const std::vector<uint8_t>& head = packets[0];
				preSkip = head[10] | (head[11] << 8);

				using Bytes = std::vector<uint8_t>;
				auto id = [](Bytes& out, uint32_t v) { for (int s = 24; s >= 0; s -= 8) if (v >> s) out.push_back(static_cast<uint8_t>(v >> s)); };
				auto element = [&](Bytes& out, uint32_t name, const Bytes& data) {
					id(out, name);
					out.push_back(0x01);   // 8 byte size
					for (int s = 48; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>(static_cast<uint64_t>(data.size()) >> s));
					out.insert(out.end(), data.begin(), data.end());
				};
				auto number = [&](Bytes& out, uint32_t name, uint64_t v) { Bytes b; for (int s = 56; s >= 0; s -= 8) if (!b.empty() || (v >> s) || s == 0) b.push_back(static_cast<uint8_t>(v >> s)); element(out, name, b); };
				auto real = [&](Bytes& out, uint32_t name, double v) { uint64_t u; std::memcpy(&u, &v, 8); Bytes b; for (int s = 56; s >= 0; s -= 8) b.push_back(static_cast<uint8_t>(u >> s)); element(out, name, b); };
				auto text = [&](Bytes& out, uint32_t name, const char* t) { element(out, name, Bytes(t, t + strlen(t))); };

				Bytes ebml;
				number(ebml, 0x4286, 1); number(ebml, 0x42F7, 1); number(ebml, 0x42F2, 4); number(ebml, 0x42F3, 8);
				text(ebml, 0x4282, "webm"); number(ebml, 0x4287, 4); number(ebml, 0x4285, 2);
				Bytes info;
				number(info, 0x2AD7B1, 1000000); text(info, 0x4D80, "Lunex"); text(info, 0x5741, "Lunex");
				Bytes audio;
				real(audio, 0xB5, 48000.0); number(audio, 0x9F, std::max<uint8_t>(head[9], 1));
				Bytes track;
				number(track, 0xD7, 1); number(track, 0x73C5, 1); number(track, 0x83, 2); text(track, 0x86, "A_OPUS"); element(track, 0x63A2, head);
				number(track, 0x56AA, static_cast<uint64_t>(preSkip) * 1000000000ull / 48000); number(track, 0x56BB, 80000000);
				element(track, 0xE1, audio);
				Bytes tracks;
				element(tracks, 0xAE, track);
				Bytes segment;
				element(segment, 0x1549A966, info);
				element(segment, 0x1654AE6B, tracks);

				// Duration of a packet from its table of contents byte (48 kHz samples)
				auto samplesOf = [](const Bytes& p) -> uint32_t {
					if (p.empty()) return 0;
					const int config = p[0] >> 3, code = p[0] & 3;
					static const uint32_t silk[4] = { 480, 960, 1920, 2880 };
					const uint32_t frame = config < 12 ? silk[config & 3] : config < 16 ? ((config & 1) ? 960u : 480u) : 120u << (config & 3);
					const uint32_t frames = code == 0 ? 1 : code < 3 ? 2 : (p.size() > 1 ? p[1] & 0x3F : 0);
					return frame * frames;
				};
				uint64_t position = 0, clusterMs = 0;
				Bytes cluster;
				auto flush = [&] { if (!cluster.empty()) element(segment, 0x1F43B675, cluster); cluster.clear(); };
				for (size_t i = 2; i < packets.size(); i++) {
					const uint64_t ms = position / 48;
					if (cluster.empty() || ms - clusterMs > 5000) { flush(); clusterMs = ms; number(cluster, 0xE7, ms); }
					Bytes block = { 0x81, static_cast<uint8_t>((ms - clusterMs) >> 8), static_cast<uint8_t>(ms - clusterMs), 0x80 };
					block.insert(block.end(), packets[i].begin(), packets[i].end());
					element(cluster, 0xA3, block);
					position += samplesOf(packets[i]);
				}
				flush();
				Bytes out;
				element(out, 0x1A45DFA3, ebml);
				element(out, 0x18538067, segment);
				return out;
			}

			std::shared_ptr<AudioPcm> DecodeMediaFoundation(const std::filesystem::path& path, std::string& error) {
				const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
				struct Scope { bool Com; ~Scope() { if (Com) CoUninitialize(); } } scope{ SUCCEEDED(com) };
				static const bool s_Started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
				if (!s_Started) { error = "Media Foundation is not available"; return nullptr; }

				Com<IMFSourceReader> reader;
				Com<IStream> memory;
				Com<IMFByteStream> bytes;
				uint32_t preSkip = 0;
				std::vector<uint8_t> webm;
				const std::string ext = Lower(path.extension().string());
				if (ext == ".opus" || ext == ".ogg" || ext == ".oga") {
					std::ifstream in(path, std::ios::binary);
					webm = OggOpusToWebM(std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()), preSkip);
				}
				if (!webm.empty()) {
					memory.P = SHCreateMemStream(webm.data(), static_cast<UINT>(webm.size()));
					if (!memory.P || FAILED(MFCreateMFByteStreamOnStream(memory, &bytes))) return nullptr;
					Com<IMFAttributes> attributes;
					if (SUCCEEDED(bytes->QueryInterface(IID_PPV_ARGS(&attributes)))) attributes->SetString(MF_BYTESTREAM_CONTENT_TYPE, L"audio/webm");
					if (FAILED(MFCreateSourceReaderFromByteStream(bytes, nullptr, &reader))) { error = "Opus is not supported by this Windows"; return nullptr; }
				}
				else if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader))) { error = "unknown format (no codec installed for it)"; return nullptr; }
				reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
				const DWORD stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
				Com<IMFMediaType> wanted;
				if (FAILED(MFCreateMediaType(&wanted))) return nullptr;
				wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
				wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
				if (FAILED(reader->SetStreamSelection(stream, TRUE)) || FAILED(reader->SetCurrentMediaType(stream, nullptr, wanted))) { error = "no audio that can be decoded"; return nullptr; }
				Com<IMFMediaType> actual;
				if (FAILED(reader->GetCurrentMediaType(stream, &actual))) return nullptr;
				UINT32 channels = 0, rate = 0;
				actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
				actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
				if (!channels || !rate) { error = "unknown sample format"; return nullptr; }

				auto pcm = std::make_shared<AudioPcm>();
				pcm->Channels = channels;
				pcm->SampleRate = rate;
				while (true) {
					DWORD flags = 0;
					Com<IMFSample> sample;
					if (FAILED(reader->ReadSample(stream, 0, nullptr, &flags, nullptr, &sample)) || (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))) break;
					if (!sample.P) continue;
					Com<IMFMediaBuffer> buffer;
					if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) break;
					BYTE* data = nullptr;
					DWORD bytes = 0;
					if (FAILED(buffer->Lock(&data, nullptr, &bytes))) break;
					const float* f = reinterpret_cast<const float*>(data);
					pcm->Samples.insert(pcm->Samples.end(), f, f + bytes / sizeof(float));
					buffer->Unlock();
				}
				pcm->Frames = pcm->Samples.size() / channels;
				if (pcm->Frames == 0) { error = "empty file"; return nullptr; }
				return pcm;
			}
#endif

			struct Cached { std::shared_ptr<AudioPcm> Pcm; std::filesystem::file_time_type Time; };
			std::mutex s_Mutex;
			std::unordered_map<std::string, Cached>& Cache() { static std::unordered_map<std::string, Cached> c; return c; }
			std::string KeyOf(const std::filesystem::path& p) { return p.lexically_normal().generic_string(); }
		}

		bool IsStreamable(const std::filesystem::path& path) {
			const std::string e = Lower(path.extension().string());
			return e == ".wav" || e == ".mp3" || e == ".flac" || e == ".ogg" || e == ".oga";
		}

		std::shared_ptr<AudioPcm> Decode(const std::filesystem::path& path, std::string* errorOut) {
			std::string error;
			std::shared_ptr<AudioPcm> pcm;
			const std::string ext = Lower(path.extension().string());

			if (SynthSounds::IsOne(path)) {
				pcm = SynthSounds::Make(path.stem().string());
				if (!pcm) error = "the engine makes no sound with that name";
			}
			else if (ext == ".aif" || ext == ".aiff" || ext == ".aifc" || ext == ".au" || ext == ".snd") {
				std::ifstream in(path, std::ios::binary);
				const std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
				pcm = ext[1] == 'a' && ext[2] == 'i' ? DecodeAiff(data) : DecodeAu(data);
				if (!pcm) error = "unsupported encoding";
			}
			else {
				ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
				ma_decoder decoder;
				if (LNX_MA_DECODER_INIT_FILE(path.c_str(), &config, &decoder) == MA_SUCCESS) {
					pcm = std::make_shared<AudioPcm>();
					pcm->Channels = decoder.outputChannels;
					pcm->SampleRate = decoder.outputSampleRate;
					ma_uint64 length = 0;
					if (ma_decoder_get_length_in_pcm_frames(&decoder, &length) == MA_SUCCESS) pcm->Samples.reserve(static_cast<size_t>(length) * pcm->Channels);
					std::vector<float> chunk(static_cast<size_t>(16384) * pcm->Channels);
					while (true) {
						ma_uint64 read = 0;
						const ma_result r = ma_decoder_read_pcm_frames(&decoder, chunk.data(), 16384, &read);
						if (read) pcm->Samples.insert(pcm->Samples.end(), chunk.begin(), chunk.begin() + static_cast<size_t>(read) * pcm->Channels);
						if (r != MA_SUCCESS || read == 0) break;
					}
					ma_decoder_uninit(&decoder);
					pcm->Frames = pcm->Samples.size() / pcm->Channels;
					if (pcm->Frames == 0) pcm.reset();
				}
#ifdef _WIN32
				if (!pcm) pcm = DecodeMediaFoundation(path, error);
#endif
			}
			if (!pcm && errorOut) *errorOut = error.empty() ? "could not be read" : error;
			return pcm;
		}

		std::shared_ptr<AudioPcm> Get(const std::filesystem::path& path) {
			std::error_code ec;
			const auto time = WhenWritten(path, ec);
			if (ec) return nullptr;
			const std::string key = KeyOf(path);
			{
				std::lock_guard lock(s_Mutex);
				auto it = Cache().find(key);
				if (it != Cache().end() && it->second.Time == time) return it->second.Pcm;
			}
			std::string error;
			auto pcm = Decode(path, &error);
			if (!pcm) LNX_LOG_ERROR("Audio: {0}: {1}", path.filename().string(), error);
			std::lock_guard lock(s_Mutex);
			Cache()[key] = { pcm, time };   // failures are remembered until the file changes
			return pcm;
		}

		bool IsCached(const std::filesystem::path& path) {
			std::error_code ec;
			const auto time = WhenWritten(path, ec);
			std::lock_guard lock(s_Mutex);
			auto it = Cache().find(KeyOf(path));
			return !ec && it != Cache().end() && it->second.Time == time;
		}

		void ClearCache() {
			std::lock_guard lock(s_Mutex);
			Cache().clear();
		}

		float Duration(const std::filesystem::path& path) {
			if (IsStreamable(path) && !IsCached(path)) {
				ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
				ma_decoder decoder;
				if (LNX_MA_DECODER_INIT_FILE(path.c_str(), &config, &decoder) == MA_SUCCESS) {
					ma_uint64 length = 0;
					ma_decoder_get_length_in_pcm_frames(&decoder, &length);
					const float seconds = decoder.outputSampleRate ? static_cast<float>(static_cast<double>(length) / decoder.outputSampleRate) : 0.0f;
					ma_decoder_uninit(&decoder);
					return seconds;
				}
			}
			auto pcm = Get(path);
			return pcm ? pcm->Seconds() : 0.0f;
		}

		std::vector<glm::vec2> Waveform(const AudioPcm& pcm, int columns) {
			std::vector<glm::vec2> out(static_cast<size_t>(std::max(columns, 1)), glm::vec2(0.0f));
			if (pcm.Frames == 0) return out;
			for (size_t c = 0; c < out.size(); c++) {
				const uint64_t a = pcm.Frames * c / out.size(), b = std::max(a + 1, pcm.Frames * (c + 1) / out.size());
				const uint64_t step = std::max<uint64_t>(1, (b - a) / 256);
				float mn = 1.0f, mx = -1.0f;
				for (uint64_t f = a; f < b; f += step) {
					float v = 0.0f;
					for (uint32_t ch = 0; ch < pcm.Channels; ch++) v += pcm.Samples[f * pcm.Channels + ch];
					v /= static_cast<float>(pcm.Channels);
					mn = std::min(mn, v);
					mx = std::max(mx, v);
				}
				out[c] = { mn, mx };
			}
			return out;
		}
	}

}
