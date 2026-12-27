#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/AudioSystem.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioWwise.h"
#include "Audio/AudioMusic.h"

#include <cstring>

// Sounds, audio sources, game parameters and the mixer

namespace Lunex::ScriptBindings {

	void BindAudio(GameServices& services) {
		// Audio
		static auto idOf = [](void* handle) -> uint64_t {
			if (!handle) return 0;
			Entity e = EntityOf(handle);
			return e ? static_cast<uint64_t>(e.GetUUID()) : 0;
		};
		static auto sourceOf = [](void* handle) -> AudioSourceComponent* {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<AudioSourceComponent>() ? &e.GetComponent<AudioSourceComponent>() : nullptr;
		};
		static constexpr const char* kNoSource = "has no Audio Source component";
		static auto sourceFor = [](void* handle, const char* function) {
			return ComponentFor<AudioSourceComponent>(handle, function, kNoSource);
		};
		static auto busExists = [](const char* bus) {
			for (const AudioBusInfo& info : AudioEngine::GetMixer().Buses) if (info.Name == bus) return true;
			return false;
		};
		services.AudioPlay = [](const char* source, const float* position, float volume, float pitch, int loop, const char* bus) -> uint64_t {
			if (!source) return 0;
			AudioPlayParams p;
			p.Volume = volume;
			p.Pitch = pitch;
			if (loop >= 0) p.Loop = loop != 0;
			if (bus) p.Bus = bus;
			if (position) {
				p.Position = { position[0], position[1], position[2] };
				// Played at a place: spatial even when the asset is not
				Ref<AudioAsset> asset = AudioAsset::GetOrLoad(AudioAsset::Resolve(source));
				AudioSpatial s = asset ? AudioEngine::SpatialOf(*asset) : AudioSpatial{};
				s.Enabled = true;
				if (asset) p.Spatial = s;
			}
			return AudioEngine::Play(source, p);
		};
		services.AudioPostEvent = [](const char* name, void* handle) -> uint64_t {
			if (!name) return 0;
			AudioPlayParams p;
			if (Entity e = EntityOf(handle)) {
				const glm::mat4 world = CurrentScene()->GetWorldTransform(e);
				p.Entity = static_cast<uint64_t>(e.GetUUID());
				p.Position = glm::vec3(world[3]);
				p.Direction = -glm::vec3(world[2]);
			}
			return AudioEngine::PostEvent(name, p);
		};
		services.AudioStop = [](uint64_t v, float fade) { AudioEngine::Stop(v, fade); };
		services.AudioStopAll = [] { AudioEngine::StopAll(); };
		services.AudioSetPaused = [](uint64_t v, bool paused) { AudioEngine::SetPaused(v, paused); };
		services.AudioSetVolume = [](uint64_t v, float volume) { AudioEngine::SetVolume(v, volume); };
		services.AudioSetPitch = [](uint64_t v, float pitch) { AudioEngine::SetPitch(v, pitch); };
		services.AudioSeek = [](uint64_t v, float seconds) { AudioEngine::Seek(v, seconds); };
		services.AudioIsPlaying = [](uint64_t v) { return AudioEngine::IsPlaying(v); };
		services.AudioGetTime = [](uint64_t v) { return AudioEngine::GetTime(v); };
		services.AudioGetDuration = [](uint64_t v) { return AudioEngine::GetDuration(v); };
		services.AudioSourcePlay = [](void* handle, const char* source) -> uint64_t {
			auto* c = sourceFor(handle, source ? "audio.PlayOnSource" : "audio.Play");
			if (!c) return 0;
			if (source && *source) c->Source = source;
			if (c->Source.empty()) Warn("audio.Play", handle, "has an Audio Source without a sound");
			return AudioSystem::Play(EntityOf(handle));
		};
		services.AudioSourceStop = [](void* handle, float fade) {
			if (ComponentToStop<AudioSourceComponent>(handle, "audio.Stop", kNoSource)) AudioSystem::Stop(EntityOf(handle), fade);
		};
		services.AudioSourceIsPlaying = [](void* handle) { auto* c = sourceOf(handle); return c && c->Voice.ID && AudioEngine::IsPlaying(c->Voice.ID); };
		services.AudioSourceSetVolume = [](void* handle, float v) { if (auto* c = sourceFor(handle, "audio.SetVolume")) c->Volume = std::max(v, 0.0f); };
		services.AudioSourceSetPitch = [](void* handle, float v) { if (auto* c = sourceFor(handle, "audio.SetPitch")) c->Pitch = std::max(v, 0.01f); };
		services.AudioSetParameter = [](const char* name, float v, void* handle) { if (name) AudioEngine::SetParameter(name, v, idOf(handle)); };
		services.AudioGetParameter = [](const char* name) { return name ? AudioEngine::GetParameter(name) : 0.0f; };
		services.AudioSetSwitch = [](const char* group, const char* v, void* handle) { if (group && v) AudioEngine::SetSwitch(group, v, idOf(handle)); };
		services.AudioSetState = [](const char* group, const char* v) { if (group && v) AudioEngine::SetState(group, v); };
		services.AudioTrigger = [](const char* name, void* handle) { if (name) Wwise::PostTrigger(name, idOf(handle)); };
		services.AudioSetBusVolume = [](const char* bus, float db) {
			if (!bus) return;
			if (busExists(bus)) AudioEngine::SetBusVolume(bus, db);
			else WarnCall("audio.SetBusVolume", "the mixer has no bus called", bus);
		};
		services.AudioGetBusVolume = [](const char* bus) { return bus ? AudioEngine::GetBusVolume(bus) : 0.0f; };
		services.AudioSetBusMute = [](const char* bus, bool mute) {
			if (!bus) return;
			if (busExists(bus)) AudioEngine::SetBusMute(bus, mute);
			else WarnCall("audio.SetBusMute", "the mixer has no bus called", bus);
		};
		services.AudioSetSnapshot = [](const char* name, float seconds) {
			AudioEngine::SetSnapshot(name ? name : "", seconds);
			if (!name || !*name) return;   // back to the mixer
			for (const AudioSnapshot& snapshot : AudioEngine::GetMixer().Snapshots) if (snapshot.Name == name) return;
			WarnCall("audio.SetSnapshot", "the mixer has no snapshot called", name);
		};
		services.AudioLoadBank = [](const char* name) { return name && Wwise::LoadBank(name); };
		services.AudioUnloadBank = [](const char* name) { if (name) Wwise::UnloadBank(name); };
	}

	// "Lunex.Music" and "Lunex.Audio"
	void BindMusicService() {
		static auto copy = [](const std::string& text, char* out, int size) {
			if (!out || size <= 0) return static_cast<int>(text.size());
			std::snprintf(out, static_cast<size_t>(size), "%s", text.c_str());
			return static_cast<int>(text.size());
		};
		static MusicService m{};
		m.Size = sizeof(MusicService);
		m.Play = [](const char* music, float fadeIn, const char* section) { return music && AudioMusic::Play(AudioAsset::Resolve(music), fadeIn, section ? section : ""); };
		m.Stop = [](float fade) { AudioMusic::Stop(fade); };
		// (a section or stinger the music does not have is said by AudioMusic)
		m.GoTo = [](const char* section, int sync) {
			if (section && AudioMusic::GoTo(section, sync)) return true;
			if (!AudioMusic::GetStatus().Playing) WarnCall("music.GoTo", "no music is playing");
			return false;
		};
		m.Stinger = [](const char* name) {
			if (name && AudioMusic::PlayStinger(name)) return true;
			if (!AudioMusic::GetStatus().Playing) WarnCall("music.PlayStinger", "no music is playing");
			return false;
		};
		m.SetVolume = [](float volume) { AudioMusic::SetVolume(volume); };
		m.GetStatus = [](char* section, char* next, int size, float* position, int* bar, int* beat, int* loops) {
			const MusicStatus s = AudioMusic::GetStatus();
			copy(s.Section, section, size);
			copy(s.Next, next, size);
			if (position) *position = static_cast<float>(s.Position);
			if (bar) *bar = s.Bar;
			if (beat) *beat = s.Beat;
			if (loops) *loops = s.Loops;
			return s.Playing;
		};
		RegisterService("Lunex.Music", &m);

		static auto idOf = [](void* handle) -> uint64_t { Entity e = handle ? EntityOf(handle) : Entity{}; return e ? static_cast<uint64_t>(e.GetUUID()) : 0; };
		static AudioService a{};
		a.Size = sizeof(AudioService);
		a.GetState = [](const char* group, char* out, int size) { return copy(group ? AudioEngine::GetState(group) : std::string(), out, size); };
		a.GetSwitch = [](const char* group, void* entity, char* out, int size) { return copy(group ? AudioEngine::GetSwitch(group, idOf(entity)) : std::string(), out, size); };
		a.GetParameter = [](const char* name, void* entity) { return name ? AudioEngine::GetParameter(name, idOf(entity)) : 0.0f; };
		a.GetVoices = [](AudioVoiceDesc* out, int max) {
			const auto voices = AudioEngine::GetVoices();
			int n = 0;
			for (const AudioVoiceInfo& v : voices) {
				if (v.Preview) continue;
				if (out && n < max) {
					AudioVoiceDesc& d = out[n];
					d = {};
					d.Voice = v.ID;
					copy(v.Name, d.Name, sizeof(d.Name));
					copy(v.Clip, d.Clip, sizeof(d.Clip));
					copy(v.Bus, d.Bus, sizeof(d.Bus));
					d.Time = v.Time; d.Duration = v.Duration; d.Volume = v.Volume; d.Pitch = v.Pitch; d.Distance = v.Distance;
				}
				n++;
			}
			return n;
		};
		a.GetBusLevel = [](const char* bus, float* lr) {
			const glm::vec2 level = bus ? AudioEngine::GetBusLevel(bus) : glm::vec2(0.0f);
			if (lr) { lr[0] = level.x; lr[1] = level.y; }
		};
		RegisterService("Lunex.Audio", &a);
	}

}
