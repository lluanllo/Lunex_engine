#include "stpch.h"
#include "ScriptBindings.h"
#include "Scene/Systems/AudioSystem.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioWwise.h"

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
				AudioSpatial s = asset ? asset->Spatial : AudioSpatial{};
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
			auto* c = sourceOf(handle);
			if (!c) return 0;
			if (source && *source) c->Source = source;
			return AudioSystem::Play(EntityOf(handle));
		};
		services.AudioSourceStop = [](void* handle, float fade) { AudioSystem::Stop(EntityOf(handle), fade); };
		services.AudioSourceIsPlaying = [](void* handle) { auto* c = sourceOf(handle); return c && c->Voice.ID && AudioEngine::IsPlaying(c->Voice.ID); };
		services.AudioSourceSetVolume = [](void* handle, float v) { if (auto* c = sourceOf(handle)) c->Volume = std::max(v, 0.0f); };
		services.AudioSourceSetPitch = [](void* handle, float v) { if (auto* c = sourceOf(handle)) c->Pitch = std::max(v, 0.01f); };
		services.AudioSetParameter = [](const char* name, float v, void* handle) { if (name) AudioEngine::SetParameter(name, v, idOf(handle)); };
		services.AudioGetParameter = [](const char* name) { return name ? AudioEngine::GetParameter(name) : 0.0f; };
		services.AudioSetSwitch = [](const char* group, const char* v, void* handle) { if (group && v) Wwise::SetSwitch(group, v, idOf(handle)); };
		services.AudioSetState = [](const char* group, const char* v) { if (group && v) Wwise::SetState(group, v); };
		services.AudioTrigger = [](const char* name, void* handle) { if (name) Wwise::PostTrigger(name, idOf(handle)); };
		services.AudioSetBusVolume = [](const char* bus, float db) { if (bus) AudioEngine::SetBusVolume(bus, db); };
		services.AudioGetBusVolume = [](const char* bus) { return bus ? AudioEngine::GetBusVolume(bus) : 0.0f; };
		services.AudioSetBusMute = [](const char* bus, bool mute) { if (bus) AudioEngine::SetBusMute(bus, mute); };
		services.AudioSetSnapshot = [](const char* name, float seconds) { AudioEngine::SetSnapshot(name ? name : "", seconds); };
		services.AudioLoadBank = [](const char* name) { return name && Wwise::LoadBank(name); };
		services.AudioUnloadBank = [](const char* name) { if (name) Wwise::UnloadBank(name); };
	}

}
