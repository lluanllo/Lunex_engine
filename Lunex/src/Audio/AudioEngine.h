#pragma once

/**
 * @file AudioEngine.h
 * @brief Sound playback: voices, mixer buses with effects, game parameters, states and switches,
 *        snapshots, ducking, sample exact scheduling (the music of AudioMusic.h)
 *
 * Device and mixing: miniaudio. Wwise (AudioWwise.h) runs next to it when the engine is built with
 * its SDK: PostEvent asks Wwise first and then looks for a .luaudio asset with that name.
 *
 * The mixer of a project is saved in <project>/AudioMixer.yaml.
 */

#include "AudioAsset.h"

#include <glm/glm.hpp>

#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	using AudioVoice = uint64_t;   // 0 = none

	struct AudioPlayParams {
		std::optional<AudioSlice> Slice;          // instead of that of the clip
		uint64_t Entity = 0;                      // for per entity stops and Wwise game objects
		glm::vec3 Position{ 0.0f };
		glm::vec3 Direction{ 0.0f, 0.0f, -1.0f };
		float Volume = 1.0f, Pitch = 1.0f;        // on top of the asset's
		std::optional<bool> Loop;
		std::optional<AudioSpatial> Spatial;      // instead of the asset's
		std::string Bus;                          // instead of the asset's
		std::string Switch;                       // value of the asset's switch for this voice, instead of the entity's
		float FadeIn = -1.0f;                     // < 0: the asset's
		uint64_t StartAt = 0;                     // engine clock (GetClock) of its first sample, 0 = now
		bool Preview = false;                     // editor audition: not part of the game, heard without a place
	};

	// Effects of a bus, all optional
	struct AudioBusEffects {
		float LowPass = 20000.0f;       // Hz, 20000 = off
		float HighPass = 20.0f;         // Hz, 20 = off
		float ReverbWet = 0.0f;         // 0 = off
		float ReverbRoom = 0.6f;
		float ReverbDamp = 0.5f;
		float EchoWet = 0.0f;           // 0 = off
		float EchoTime = 0.3f;          // seconds
		float EchoFeedback = 0.35f;
		float CompressThreshold = 0.0f; // dB, 0 = off
		float CompressRatio = 4.0f;
		bool Limiter = false;
	};

	struct AudioBusInfo {
		std::string Name, Parent;       // Parent empty = Master
		float VolumeDb = 0.0f;
		bool Mute = false, Solo = false;
		bool IgnorePause = false;       // keeps playing while the game is paused
		AudioBusEffects Effects;
	};

	// Game parameter (RTPC) driving the mixer
	struct AudioBinding {
		enum class Target { BusVolume = 0, BusLowPass, BusReverb, BusPitch };
		std::string Parameter;
		Target What = Target::BusVolume;
		std::string Bus = "Master";
		float InMin = 0.0f, InMax = 1.0f;
		float OutMin = -60.0f, OutMax = 0.0f;
	};

	// `Target` gets quieter while `Source` sounds (voices over music)
	struct AudioDuck {
		std::string Source, Target;
		float AmountDb = -12.0f;
		float ThresholdDb = -40.0f;
		float Attack = 0.1f, Release = 0.6f;
	};

	// Named state of the buses, blended in with SetSnapshot
	struct AudioSnapshot {
		struct Bus { std::string Name; float VolumeDb = 0.0f; float LowPass = 20000.0f; float ReverbWet = 0.0f; };
		std::string Name;
		std::vector<Bus> Buses;
	};

	// A distance with a name, for many sounds: changing it changes all of them
	struct AudioAttenuation {
		std::string Name;
		AudioSpatial Spatial;
	};

	struct AudioMixer {
		std::vector<AudioBusInfo> Buses;         // [0] = Master
		std::vector<AudioBinding> Bindings;
		std::vector<AudioDuck> Ducks;
		std::vector<AudioSnapshot> Snapshots;
		std::vector<AudioAttenuation> Attenuations;
		int MaxVoices = 128;
		float DopplerFactor = 1.0f;
		// Wwise
		bool WwiseEnabled = false;
		std::string WwiseBanks = "SoundBanks";   // folder, relative to the assets
		std::string WwiseLanguage = "English(US)";
		std::vector<std::string> WwiseLoad;      // banks loaded with the project (Init is always first)
	};

	struct AudioVoiceInfo {
		AudioVoice ID = 0;
		std::string Name, Bus, Clip;            // Clip: file name of the clip that was picked
		float Time = 0.0f, Duration = 0.0f, Volume = 1.0f, Pitch = 1.0f, Distance = 0.0f;
		float Heard = 1.0f;                     // Volume with what the distance and the walls take away
		bool Spatial = false, Loop = false, Paused = false, Streaming = false, Preview = false, Virtual = false;
	};

	// A sound that was asked for and did not play, or was cut short to make room
	struct AudioDropInfo {
		std::string Name, Reason;
		int Times = 1;                          // it happened
		double Ago = 0.0;                       // seconds since the last time
	};

	class AudioEngine {
	public:
		// Opens the device on first use. False when there is no sound device.
		static bool Init();
		static void Shutdown();
		static bool IsReady();
		// Once per frame from the application loop
		static void Update(float deltaTime);

		// ---- Playback ----
		static AudioVoice Play(const Ref<AudioAsset>& asset, const AudioPlayParams& params = {});
		// Asset path, audio file, or event name
		static AudioVoice Play(const std::string& source, const AudioPlayParams& params = {});
		// Wwise event when available, else the .luaudio asset with that name
		static AudioVoice PostEvent(const std::string& name, const AudioPlayParams& params = {});
		static void Stop(AudioVoice voice, float fade = -1.0f);
		// Ends at that engine clock, fading out over the `fade` seconds before it
		static void StopAt(AudioVoice voice, uint64_t clock, float fade = 0.0f);
		static void StopEntity(uint64_t entity, float fade = -1.0f);
		static void StopAll(bool includePreviews = false);
		static void StopPreviews();
		static void SetPaused(AudioVoice voice, bool paused);
		static void SetVolume(AudioVoice voice, float volume);
		static void SetPitch(AudioVoice voice, float pitch);
		static void SetTransform(AudioVoice voice, const glm::vec3& position, const glm::vec3& direction, const glm::vec3& velocity);
		// How it is heard from its place, while it plays. Whether it has a place at all is set by Play
		static void SetSpatial(AudioVoice voice, const AudioSpatial& spatial);
		static void Seek(AudioVoice voice, float seconds);
		static bool IsPlaying(AudioVoice voice);
		// Exists but does not advance: paused, held by the game pause or still loading
		static bool IsHeld(AudioVoice voice);
		static float GetTime(AudioVoice voice);
		static float GetDuration(AudioVoice voice);
		// Exact cursor and length in seconds
		static double GetPosition(AudioVoice voice);
		static double GetLength(AudioVoice voice);

		// How a sound is heard by distance: its own settings, or those of the attenuation it names
		static AudioSpatial SpatialOf(const AudioAsset& asset);
		// The metres from which previews are heard (< 0: next to the listener)
		static void SetPreviewDistance(float metres);
		static float GetPreviewDistance();
		// The nodes of a sound graph that are doing something, of the last voice of that asset (for the editor)
		static std::vector<uint64_t> GetActiveNodes(const AudioAsset& asset);

		// Frames the device has played: the clock of StartAt / StopAt
		static uint64_t GetClock();
		// Decodes a file in the background. True once Play can start it without waiting
		static bool Preload(const std::filesystem::path& file);
		static std::vector<AudioVoiceInfo> GetVoices();
		// The latest ones, newest first
		static std::vector<AudioDropInfo> GetDropped();
		static void ClearDropped();

		static void SetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up, const glm::vec3& velocity);
		static glm::vec3 GetListenerPosition();
		// Distance test of a segment against the world: 0 = clear, 1 = fully blocked
		static void SetOcclusionTest(std::function<float(const glm::vec3& from, const glm::vec3& to)> test);
		// Called by the running scene every frame: voices wait while it stops updating (editor pause)
		static void SetGameRunning(bool running);
		// The game is paused (time scale 0): buses without IgnorePause stop
		static void SetGamePaused(bool paused);

		// ---- Mixer ----
		static AudioMixer& GetMixer();
		static void ApplyMixer();                          // after editing GetMixer()
		static void SaveMixer();
		static std::vector<std::string> GetBusNames();
		static void SetBusVolume(const std::string& bus, float db);
		static float GetBusVolume(const std::string& bus);
		static void SetBusMute(const std::string& bus, bool mute);
		// Peak level of the last moments, left / right, linear
		static glm::vec2 GetBusLevel(const std::string& bus);
		// Game parameters: global, or of one entity (its sounds use it before the global one)
		static void SetParameter(const std::string& name, float value, uint64_t entity = 0);
		static float GetParameter(const std::string& name, uint64_t entity = 0);
		static const std::unordered_map<std::string, float>& GetParameters();
		// States (global) and switches (per entity, else the state of that group). Wwise gets them too.
		// A state changes the section of the music that follows that group.
		static void SetState(const std::string& group, const std::string& value);
		static std::string GetState(const std::string& group);
		static const std::unordered_map<std::string, std::string>& GetStates();
		static void SetSwitch(const std::string& group, const std::string& value, uint64_t entity);
		static std::string GetSwitch(const std::string& group, uint64_t entity);
		// Parameters, states and switches back to none (the scene stopped)
		static void ResetGameState();

		static void SetSnapshot(const std::string& name, float seconds);   // "" = back to the mixer
		static const std::string& GetSnapshot();
		// Extra reverb from the zones the listener is in (wet, room, damp)
		static void SetZoneReverb(const std::string& bus, float wet, float room, float damp);

		// Names of the .luaudio assets of the project
		static std::vector<std::string> GetEventNames();
		static std::filesystem::path FindEvent(const std::string& name);
		static void RefreshEvents();

		static const char* GetDeviceName();
		static uint32_t GetSampleRate();
	};

}
