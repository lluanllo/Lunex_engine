#include "stpch.h"
#include "AudioMusic.h"
#include "AudioEngine.h"

#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace Lunex {

	// ============================================================================
	// ASSET
	// ============================================================================

	int MusicAsset::FindSection(const std::string& name) const {
		for (int i = 0; i < static_cast<int>(Sections.size()); i++) if (Sections[i].Name == name) return i;
		return -1;
	}

	const MusicStinger* MusicAsset::FindStinger(const std::string& name) const {
		for (const MusicStinger& s : Stingers) if (s.Name == name) return &s;
		return nullptr;
	}

	MusicTransition MusicAsset::TransitionFor(const std::string& from, const std::string& to) const {
		// Exact pair first, then one side "any", then any to any
		const auto match = [](const std::string& rule, const std::string& name) { return rule == name; };
		const auto any = [](const std::string& rule) { return rule.empty() || rule == "*"; };
		for (const MusicTransition& t : Transitions) if (match(t.From, from) && match(t.To, to)) return t;
		for (const MusicTransition& t : Transitions) if (match(t.From, from) && any(t.To)) return t;
		for (const MusicTransition& t : Transitions) if (any(t.From) && match(t.To, to)) return t;
		for (const MusicTransition& t : Transitions) if (any(t.From) && any(t.To)) return t;
		return {};
	}

	std::string MusicAsset::ToText() const {
		YAML::Emitter out;
		out << YAML::BeginMap << YAML::Key << "Music" << YAML::BeginMap;
		out << YAML::Key << "Version" << YAML::Value << 1;
		out << YAML::Key << "Tempo" << YAML::Value << Tempo;
		out << YAML::Key << "BeatsPerBar" << YAML::Value << BeatsPerBar;
		out << YAML::Key << "Bus" << YAML::Value << Bus;
		out << YAML::Key << "Volume" << YAML::Value << Volume;
		out << YAML::Key << "StateGroup" << YAML::Value << StateGroup;
		out << YAML::Key << "Start" << YAML::Value << Start;
		out << YAML::Key << "Sections" << YAML::BeginSeq;
		for (const MusicSection& s : Sections) {
			out << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << s.Name << YAML::Key << "Loop" << YAML::Value << s.Loop << YAML::Key << "Next" << YAML::Value << s.Next;
			out << YAML::Key << "Layers" << YAML::BeginSeq;
			for (const MusicLayer& l : s.Layers)
				out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << l.Name << YAML::Key << "Clip" << YAML::Value << l.Clip << YAML::Key << "Volume" << YAML::Value << l.Volume
					<< YAML::Key << "Parameter" << YAML::Value << l.Parameter << YAML::Key << "InMin" << YAML::Value << l.InMin << YAML::Key << "InMax" << YAML::Value << l.InMax
					<< YAML::Key << "Fade" << YAML::Value << l.Fade << YAML::EndMap;
			out << YAML::EndSeq << YAML::EndMap;
		}
		out << YAML::EndSeq;
		out << YAML::Key << "Transitions" << YAML::BeginSeq;
		for (const MusicTransition& t : Transitions)
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "From" << YAML::Value << t.From << YAML::Key << "To" << YAML::Value << t.To << YAML::Key << "Sync" << YAML::Value << static_cast<int>(t.Sync)
				<< YAML::Key << "Fade" << YAML::Value << t.Fade << YAML::Key << "Clip" << YAML::Value << t.Clip << YAML::EndMap;
		out << YAML::EndSeq;
		out << YAML::Key << "Stingers" << YAML::BeginSeq;
		for (const MusicStinger& s : Stingers)
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << s.Name << YAML::Key << "Clip" << YAML::Value << s.Clip << YAML::Key << "Sync" << YAML::Value << static_cast<int>(s.Sync)
				<< YAML::Key << "Volume" << YAML::Value << s.Volume << YAML::EndMap;
		out << YAML::EndSeq;
		out << YAML::EndMap << YAML::EndMap;
		return out.c_str();
	}

	bool MusicAsset::FromText(const std::string& text) {
		try {
			const YAML::Node root = YAML::Load(text)["Music"];
			if (!root) return false;
			Tempo = root["Tempo"].as<float>(120.0f);
			BeatsPerBar = root["BeatsPerBar"].as<int>(4);
			Bus = root["Bus"].as<std::string>("Music");
			Volume = root["Volume"].as<float>(1.0f);
			StateGroup = root["StateGroup"].as<std::string>("");
			Start = root["Start"].as<std::string>("");
			Sections.clear();
			for (const auto& n : root["Sections"]) {
				MusicSection s;
				s.Name = n["Name"].as<std::string>("");
				s.Loop = n["Loop"].as<bool>(true);
				s.Next = n["Next"].as<std::string>("");
				for (const auto& l : n["Layers"]) {
					MusicLayer layer;
					layer.Name = l["Name"].as<std::string>("");
					layer.Clip = l["Clip"].as<std::string>("");
					layer.Volume = l["Volume"].as<float>(1.0f);
					layer.Parameter = l["Parameter"].as<std::string>("");
					layer.InMin = l["InMin"].as<float>(0.0f);
					layer.InMax = l["InMax"].as<float>(1.0f);
					layer.Fade = l["Fade"].as<float>(1.0f);
					s.Layers.push_back(layer);
				}
				Sections.push_back(s);
			}
			Transitions.clear();
			for (const auto& n : root["Transitions"]) {
				MusicTransition t;
				t.From = n["From"].as<std::string>("*");
				t.To = n["To"].as<std::string>("*");
				t.Sync = static_cast<MusicSync>(std::clamp(n["Sync"].as<int>(2), 0, 3));
				t.Fade = n["Fade"].as<float>(1.0f);
				t.Clip = n["Clip"].as<std::string>("");
				Transitions.push_back(t);
			}
			Stingers.clear();
			for (const auto& n : root["Stingers"]) {
				MusicStinger s;
				s.Name = n["Name"].as<std::string>("");
				s.Clip = n["Clip"].as<std::string>("");
				s.Sync = static_cast<MusicSync>(std::clamp(n["Sync"].as<int>(1), 0, 3));
				s.Volume = n["Volume"].as<float>(1.0f);
				Stingers.push_back(s);
			}
			return true;
		}
		catch (const YAML::Exception& e) {
			LNX_LOG_ERROR("Music {0}: {1}", Path.string(), e.what());
			return false;
		}
	}

	bool MusicAsset::Save() const {
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path, std::ios::trunc);
		return static_cast<bool>(file << ToText());
	}

	Ref<MusicAsset> MusicAsset::GetOrLoad(const std::filesystem::path& path) {
		if (path.empty()) return nullptr;
		static std::unordered_map<std::string, Ref<MusicAsset>> s_Cache;
		auto& cached = s_Cache[path.lexically_normal().generic_string()];
		std::error_code ec;
		const auto time = std::filesystem::last_write_time(path, ec);
		if (ec) { cached.reset(); return nullptr; }
		if (cached && cached->m_Time == time) return cached;
		// Edited outside: the same object is refreshed (the player and the editor hold it)
		Ref<MusicAsset> asset = cached ? cached : CreateRef<MusicAsset>();
		asset->Path = path;
		asset->Name = path.stem().string();
		asset->m_Time = time;
		std::ifstream in(path);
		std::stringstream text;
		text << in.rdbuf();
		if (!asset->FromText(text.str())) return nullptr;
		return cached = asset;
	}

	Ref<MusicAsset> MusicAsset::CreateNew(const std::filesystem::path& path) {
		MusicAsset asset;
		asset.Path = path;
		MusicSection section;
		section.Name = "Main";
		asset.Sections.push_back(section);
		if (!asset.Save()) return nullptr;
		return GetOrLoad(path);
	}

	// ============================================================================
	// PLAYER
	// ============================================================================

	namespace {
		constexpr double kLead = 0.03;     // nothing is scheduled closer than this to now
		constexpr double kWindow = 0.15;   // a boundary is committed this long before it

		struct LayerVoice { AudioVoice Voice = 0; int Layer = 0; float Level = 0.0f; };

		// A section that plays (or will) from the clock `Start`
		struct Part {
			int Section = -1;
			std::vector<LayerVoice> Voices;
			uint64_t Start = 0;
			double Length = 0.0;
		};

		struct Player {
			Ref<MusicAsset> Music;
			bool Active = false, Preview = false;
			int StartIndex = -1;
			float FadeIn = 1.0f, Volume = 1.0f;
			Part Current, Next;
			std::vector<AudioVoice> Others;   // fading sections, bridges, stingers
			int Pending = -1, PendingSync = -1;
			std::vector<MusicStinger> Stingers;
			uint64_t LastClock = 0;
		};
		Player& P() { static Player p; return p; }

		double Rate() { return static_cast<double>(AudioEngine::GetSampleRate()); }

		float LayerTarget(const MusicLayer& l) {
			if (l.Parameter.empty()) return l.Volume;
			const float range = l.InMax - l.InMin, value = AudioEngine::GetParameter(l.Parameter);
			const float t = std::abs(range) > 1e-6f ? std::clamp((value - l.InMin) / range, 0.0f, 1.0f) : (value >= l.InMax ? 1.0f : 0.0f);
			return l.Volume * t;
		}

		bool Loaded(const std::string& clip) { return clip.empty() || AudioEngine::Preload(AudioAsset::Resolve(clip)); }
		bool Loaded(const MusicSection& s) {
			bool ok = true;
			for (const MusicLayer& l : s.Layers) ok = Loaded(l.Clip) && ok;   // every one starts loading
			return ok;
		}

		AudioPlayParams Params(uint64_t at, float fade) {
			const Player& p = P();
			AudioPlayParams params;
			params.Bus = p.Music->Bus;
			params.StartAt = at;
			params.FadeIn = fade;
			params.Preview = p.Preview;
			params.Spatial = AudioSpatial{};
			params.Loop = false;
			return params;
		}

		Part StartSection(int index, uint64_t at, float fade) {
			Player& p = P();
			Part part;
			part.Section = index;
			part.Start = at;
			const MusicSection& s = p.Music->Sections[static_cast<size_t>(index)];
			for (int i = 0; i < static_cast<int>(s.Layers.size()); i++) {
				const MusicLayer& l = s.Layers[static_cast<size_t>(i)];
				if (l.Clip.empty()) continue;
				AudioPlayParams params = Params(at, fade);
				params.Loop = s.Loop;
				const float level = LayerTarget(l);
				params.Volume = level * p.Music->Volume * p.Volume;
				const AudioVoice voice = AudioEngine::Play(AudioAsset::Resolve(l.Clip).string(), params);
				if (!voice) continue;
				part.Voices.push_back({ voice, i, level });
				if (part.Length <= 0.0) part.Length = AudioEngine::GetLength(voice);
			}
			return part;
		}

		// Next point of the grid at or after `from` (seconds since the section started)
		double Boundary(MusicSync sync, double from, double length, bool loop) {
			const MusicAsset& m = *P().Music;
			const auto grid = [&](double step) { return step > 0.0 ? std::ceil(from / step - 1e-9) * step : from; };
			switch (sync) {
				case MusicSync::Beat: return grid(m.BeatLength());
				case MusicSync::Bar: return grid(m.BarLength());
				case MusicSync::End: return loop ? grid(length) : std::max(length, from);
				default: return from;
			}
		}

		void StopPart(Part& part, uint64_t at, float fade) {
			for (const LayerVoice& v : part.Voices) {
				AudioEngine::StopAt(v.Voice, at, fade);
				P().Others.push_back(v.Voice);
			}
			part = {};
		}

		void Reset() {
			Player& p = P();
			const float volume = p.Volume;
			p = {};
			p.Volume = volume;
		}

		// The first section, once its clips are decoded
		void TryStart() {
			Player& p = P();
			if (p.Current.Section >= 0 || !p.Music || !AudioEngine::IsReady()) return;
			if (p.StartIndex < 0 || p.StartIndex >= static_cast<int>(p.Music->Sections.size())) { Reset(); return; }
			if (!Loaded(p.Music->Sections[static_cast<size_t>(p.StartIndex)])) return;
			p.Current = StartSection(p.StartIndex, AudioEngine::GetClock() + static_cast<uint64_t>(kLead * Rate()), p.FadeIn);
			p.LastClock = AudioEngine::GetClock();
			if (p.Current.Voices.empty()) {
				LNX_LOG_WARN("Music {0}: the section '{1}' has no clip that can play", p.Music->Name, p.Music->Sections[static_cast<size_t>(p.StartIndex)].Name);
				Reset();
			}
		}
	}

	bool AudioMusic::Play(const std::filesystem::path& music, float fadeIn, const std::string& section, bool preview) {
		if (!AudioEngine::Init()) return false;
		Ref<MusicAsset> asset = MusicAsset::GetOrLoad(music);
		if (!asset || asset->Sections.empty()) { LNX_LOG_WARN("Music: {0} cannot be played", music.string()); return false; }
		Player& p = P();
		if (p.Active) Stop(std::max(fadeIn, 0.05f));
		Reset();
		p.Music = asset;
		p.Active = true;
		p.Preview = preview;
		p.FadeIn = std::max(fadeIn, 0.0f);
		p.StartIndex = asset->FindSection(section);
		if (p.StartIndex < 0 && !asset->StateGroup.empty()) p.StartIndex = asset->FindSection(AudioEngine::GetState(asset->StateGroup));
		if (p.StartIndex < 0) p.StartIndex = asset->FindSection(asset->Start);
		if (p.StartIndex < 0) p.StartIndex = 0;
		for (const MusicSection& s : asset->Sections) Loaded(s);   // the rest decode in the background
		for (const MusicTransition& t : asset->Transitions) Loaded(t.Clip);
		for (const MusicStinger& s : asset->Stingers) Loaded(s.Clip);
		TryStart();
		return true;
	}

	void AudioMusic::Stop(float fade) {
		Player& p = P();
		if (!p.Active) return;
		const uint64_t at = AudioEngine::GetClock() + static_cast<uint64_t>(std::max(fade, 0.0f) * Rate());
		std::vector<AudioVoice> voices = p.Others;
		for (const Part* part : { &p.Current, &p.Next }) for (const LayerVoice& v : part->Voices) voices.push_back(v.Voice);
		for (AudioVoice v : voices) {
			if (fade > 0.0f) AudioEngine::StopAt(v, at, fade);
			else AudioEngine::Stop(v, 0.0f);
		}
		Reset();
	}

	bool AudioMusic::GoTo(const std::string& section, int sync) {
		Player& p = P();
		if (!p.Active || !p.Music) return false;
		const int index = p.Music->FindSection(section);
		if (index < 0) { LNX_LOG_WARN("Music {0}: there is no section '{1}'", p.Music->Name, section); return false; }
		if (p.Current.Section < 0) { p.StartIndex = index; return true; }   // not started yet
		const int now = p.Next.Section >= 0 ? p.Next.Section : p.Current.Section;
		if (index == now) { p.Pending = -1; return true; }
		p.Pending = index;
		p.PendingSync = sync;
		return true;
	}

	bool AudioMusic::PlayStinger(const std::string& name) {
		Player& p = P();
		if (!p.Active || !p.Music) return false;
		const MusicStinger* s = p.Music->FindStinger(name);
		if (!s) { LNX_LOG_WARN("Music {0}: there is no stinger '{1}'", p.Music->Name, name); return false; }
		Loaded(s->Clip);
		p.Stingers.push_back(*s);
		return true;
	}

	void AudioMusic::SetVolume(float volume) { P().Volume = std::max(volume, 0.0f); }

	Ref<MusicAsset> AudioMusic::GetMusic() { return P().Active ? P().Music : nullptr; }

	MusicStatus AudioMusic::GetStatus() {
		const Player& p = P();
		MusicStatus status;
		if (!p.Active || !p.Music) return status;
		const MusicAsset& m = *p.Music;
		status.Playing = true;
		status.Music = m.Name;
		status.Tempo = m.Tempo;
		const int current = p.Current.Section >= 0 ? p.Current.Section : p.StartIndex;
		if (current >= 0 && current < static_cast<int>(m.Sections.size())) status.Section = m.Sections[static_cast<size_t>(current)].Name;
		const int next = p.Next.Section >= 0 ? p.Next.Section : p.Pending;
		if (next >= 0 && next < static_cast<int>(m.Sections.size())) status.Next = m.Sections[static_cast<size_t>(next)].Name;
		const uint64_t clock = AudioEngine::GetClock();
		if (p.Current.Section >= 0 && clock > p.Current.Start && Rate() > 0.0) {
			status.Position = static_cast<double>(clock - p.Current.Start) / Rate();
			status.Bar = static_cast<int>(status.Position / m.BarLength());
			status.Beat = static_cast<int>(status.Position / m.BeatLength()) % std::max(m.BeatsPerBar, 1);
			if (p.Current.Length > 0.0) status.Loops = static_cast<int>(status.Position / p.Current.Length);
		}
		return status;
	}

	void AudioMusic::OnState(const std::string& group, const std::string& value) {
		const Player& p = P();
		if (p.Active && p.Music && !p.Music->StateGroup.empty() && p.Music->StateGroup == group && p.Music->FindSection(value) >= 0) GoTo(value);
	}

	void AudioMusic::Forget(bool previews, bool onlyPreviews) {
		const Player& p = P();
		if (!p.Active) return;
		if (p.Preview ? previews : !onlyPreviews) Reset();
	}

	void AudioMusic::Update(float dt) {
		Player& p = P();
		if (!p.Active || !p.Music || Rate() <= 0.0) return;
		const MusicAsset& m = *p.Music;
		if (p.Current.Section < 0) { TryStart(); return; }
		if (p.Current.Section >= static_cast<int>(m.Sections.size())) { Stop(0.5f); return; }

		const double rate = Rate();
		const uint64_t clock = AudioEngine::GetClock();
		const uint64_t elapsed = clock > p.LastClock ? clock - p.LastClock : 0;
		p.LastClock = clock;
		std::erase_if(p.Others, [](AudioVoice v) { return !AudioEngine::IsPlaying(v); });

		// Held by the game pause: the music does not move, its clock neither
		const AudioVoice main = p.Current.Voices.empty() ? 0 : p.Current.Voices[0].Voice;
		if (!AudioEngine::IsPlaying(main)) {
			if (p.Next.Section < 0) { Reset(); return; }   // removed from outside, or it ended
		}
		else if (AudioEngine::IsHeld(main)) {
			p.Current.Start += elapsed;
			if (p.Next.Section >= 0) p.Next.Start += elapsed;
			return;
		}

		// The section it was going to has started
		if (p.Next.Section >= 0 && clock >= p.Next.Start) {
			p.Current = std::move(p.Next);
			p.Next = {};
		}
		const int sections = static_cast<int>(m.Sections.size());
		if (p.Current.Section >= sections) { Stop(0.5f); return; }   // edited while it plays
		if (p.Pending >= sections) p.Pending = -1;
		const MusicSection& section = m.Sections[static_cast<size_t>(p.Current.Section)];
		const double position = clock > p.Current.Start ? static_cast<double>(clock - p.Current.Start) / rate : -static_cast<double>(p.Current.Start - clock) / rate;
		const double length = p.Current.Length;

		// A section that does not loop goes on to its Next, else the music ends with it
		if (!section.Loop && p.Next.Section < 0 && p.Pending < 0) {
			const int next = m.FindSection(section.Next);
			if (next >= 0) { p.Pending = next; p.PendingSync = static_cast<int>(MusicSync::End); }
			else if (length > 0.0 && position >= length) { Reset(); return; }
		}

		// ---- Change of section, committed just before its boundary ----
		if (p.Pending >= 0 && p.Next.Section < 0 && position >= 0.0) {
			const MusicSection& target = m.Sections[static_cast<size_t>(p.Pending)];
			const MusicTransition t = m.TransitionFor(section.Name, target.Name);
			const MusicSync sync = p.PendingSync >= 0 ? static_cast<MusicSync>(std::clamp(p.PendingSync, 0, 3)) : t.Sync;
			const double boundary = Boundary(sync, position + kLead, length, section.Loop);
			if (boundary - position <= kWindow && Loaded(target) && Loaded(t.Clip)) {
				const uint64_t at = p.Current.Start + static_cast<uint64_t>(std::llround(boundary * rate));
				const float fade = std::max(t.Fade, 0.0f);
				uint64_t start = at;
				if (!t.Clip.empty()) {
					AudioPlayParams params = Params(at, 0.0f);
					params.Volume = m.Volume * p.Volume;
					if (const AudioVoice bridge = AudioEngine::Play(AudioAsset::Resolve(t.Clip).string(), params)) {
						p.Others.push_back(bridge);
						start = at + static_cast<uint64_t>(std::llround(AudioEngine::GetLength(bridge) * rate));
					}
				}
				const int index = p.Pending;
				p.Pending = -1;
				p.PendingSync = -1;
				// The current section stays Current (its clock) until the next one starts
				for (const LayerVoice& v : p.Current.Voices) { AudioEngine::StopAt(v.Voice, at + static_cast<uint64_t>(fade * rate), fade); p.Others.push_back(v.Voice); }
				p.Next = StartSection(index, start, t.Clip.empty() ? fade : 0.0f);
				if (p.Next.Voices.empty()) p.Next = {};
			}
		}

		// ---- Stingers on the next beat / bar ----
		for (size_t i = 0; i < p.Stingers.size();) {
			const MusicStinger& s = p.Stingers[i];
			const double boundary = Boundary(s.Sync, std::max(position, 0.0) + kLead, length, section.Loop);
			if (boundary - position > kWindow || !Loaded(s.Clip)) { i++; continue; }
			AudioPlayParams params = Params(p.Current.Start + static_cast<uint64_t>(std::llround(boundary * rate)), 0.0f);
			params.Volume = s.Volume * m.Volume * p.Volume;
			if (const AudioVoice v = AudioEngine::Play(AudioAsset::Resolve(s.Clip).string(), params)) p.Others.push_back(v);
			p.Stingers.erase(p.Stingers.begin() + static_cast<ptrdiff_t>(i));
		}

		// ---- Layers follow their parameters ----
		for (Part* part : { &p.Current, &p.Next }) {
			if (part->Section < 0) continue;
			const MusicSection& s = m.Sections[static_cast<size_t>(part->Section)];
			for (LayerVoice& v : part->Voices) {
				if (v.Layer >= static_cast<int>(s.Layers.size())) continue;
				const MusicLayer& l = s.Layers[static_cast<size_t>(v.Layer)];
				const float target = LayerTarget(l);
				const float step = dt / std::max(l.Fade, 0.01f) * std::max(l.Volume, 0.01f);
				v.Level = v.Level < target ? std::min(v.Level + step, target) : std::max(v.Level - step, target);
				AudioEngine::SetVolume(v.Voice, v.Level * m.Volume * p.Volume);
			}
		}
	}

}
