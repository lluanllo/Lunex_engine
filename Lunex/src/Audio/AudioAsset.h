#pragma once

/**
 * @file AudioAsset.h
 * @brief Sound asset (.luaudio) and audio file decoding
 *
 * A .luaudio asset is also an event: it is played by name ("PostEvent"), picks one of its clips
 * (random, shuffle or sequence, only among the clips of the current switch when it has a switch
 * group), varies volume and pitch, follows game parameters (modulations) and knows its bus,
 * spatialization and instance limits. Plain audio files can be used everywhere an asset is expected.
 *
 * Formats: WAV, MP3, FLAC, OGG Vorbis (built in, can be streamed), AIFF / AIFC, AU (built in) and
 * everything Windows Media Foundation opens: AAC, M4A, MP4, WMA, OPUS, AC3, 3GP, WEBM...
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	// Decoded samples, interleaved 32 bit float
	struct AudioPcm {
		uint32_t Channels = 2;
		uint32_t SampleRate = 48000;
		uint64_t Frames = 0;
		std::vector<float> Samples;
		float Seconds() const { return SampleRate ? static_cast<float>(static_cast<double>(Frames) / SampleRate) : 0.0f; }
	};

	enum class AudioRolloff { Inverse = 0, Linear, Exponential, None };

	struct AudioSpatial {
		bool Enabled = false;
		AudioRolloff Rolloff = AudioRolloff::Inverse;
		float MinDistance = 1.0f;
		float MaxDistance = 40.0f;
		float RolloffFactor = 1.0f;
		float Doppler = 1.0f;
		float ConeInner = 360.0f;       // degrees
		float ConeOuter = 360.0f;
		float ConeOuterGain = 0.2f;
		bool Occlusion = false;         // muffled behind colliders
	};

	class AudioAsset {
	public:
		enum class PlayMode { Random = 0, Shuffle, Sequence };
		struct Clip { std::string Path; float Weight = 1.0f; float Volume = 1.0f; std::string Switch; };
		std::vector<Clip> Clips;          // relative to the project assets, or absolute
		// Clips are picked among those whose Switch is the value of this group for the entity that
		// plays it (else the state of that name). Clips without a switch are the fallback.
		std::string SwitchGroup;

		// A game parameter (global, or of the entity that plays it) scales volume or pitch
		struct Modulation {
			enum class Target { Volume = 0, Pitch };
			std::string Parameter;
			Target What = Target::Volume;
			float InMin = 0.0f, InMax = 1.0f;
			float OutMin = 1.0f, OutMax = 1.0f;
			float Map(float value) const;
		};
		std::vector<Modulation> Modulations;

		PlayMode Mode = PlayMode::Random;
		float Volume = 1.0f, VolumeRandom = 0.0f;
		float Pitch = 1.0f, PitchRandom = 0.0f;
		bool Loop = false;
		bool Stream = false;              // read from disk while it plays (music, ambience)
		float FadeIn = 0.0f, FadeOut = 0.05f;
		float Delay = 0.0f;
		int Priority = 128;               // 0 = first to be stopped when there are too many voices
		int MaxInstances = 16;
		std::string Bus = "SFX";
		AudioSpatial Spatial;

		std::string Name;
		std::filesystem::path Path;

		// Index of the next clip (-1 = none)
		int PickClip(const std::string& switchValue = {});
		bool Save() const;
		// The settings as saved in the file (undo, comparisons); FromText keeps Path and Name
		std::string ToText() const;
		bool FromText(const std::string& text);

		// .luaudio or any audio file (an asset with that only clip). Cached, reloaded when the file changes.
		static Ref<AudioAsset> GetOrLoad(const std::filesystem::path& path);
		static Ref<AudioAsset> CreateNew(const std::filesystem::path& path, const std::vector<std::string>& clips = {});
		// Absolute path of a stored one (relative to the active project)
		static std::filesystem::path Resolve(const std::string& stored);
		static std::string MakeRelative(const std::filesystem::path& path);
		static bool IsAudioFile(const std::string& extension);     // ".wav"...
		static const std::vector<std::string>& Extensions();

	private:
		bool Load();
		std::filesystem::file_time_type m_Time{};
		int m_Last = -1;
		std::vector<int> m_Bag;
	};

	namespace AudioDecoder {
		// Formats that can be played straight from the file
		bool IsStreamable(const std::filesystem::path& path);
		// Whole file, null when it cannot be read. `error` explains why.
		std::shared_ptr<AudioPcm> Decode(const std::filesystem::path& path, std::string* error = nullptr);
		// Cached decode
		std::shared_ptr<AudioPcm> Get(const std::filesystem::path& path);
		// True when Get would not have to decode
		bool IsCached(const std::filesystem::path& path);
		void ClearCache();
		float Duration(const std::filesystem::path& path);
		// min / max per column, mono mix
		std::vector<glm::vec2> Waveform(const AudioPcm& pcm, int columns);
	}

}
