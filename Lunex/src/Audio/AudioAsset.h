#pragma once

/**
 * @file AudioAsset.h
 * @brief Sound asset (.luaudio) and audio file decoding
 *
 * A .luaudio asset is also an event: it is played by name ("PostEvent"), picks one of its clips
 * (random, shuffle or sequence, only among the clips of the current switch when it has a switch
 * group), varies volume and pitch, follows game parameters (modulations) and knows its bus,
 * spatialization and instance limits. Plain audio files can be used everywhere an asset is expected.
 * With a sound graph (SoundGraph.h) the graph decides what plays instead of the list of clips.
 *
 * Formats: WAV, MP3, FLAC, OGG Vorbis (built in, can be streamed), AIFF / AIFC, AU (built in) and
 * everything Windows Media Foundation opens: AAC, M4A, MP4, WMA, OPUS, AC3, 3GP, WEBM...
 */

#include "Core/Core.h"
#include "AudioSlice.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace YAML {
	class Emitter;
	class Node;
}

namespace Lunex {

	namespace Graph { class NodeGraph; }
	namespace Sound { struct Program; }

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

		// How loud it is heard from that far, 0..1 (without cone or occlusion)
		float Gain(float distance) const;
		// The physical curves never reach zero: the last stretch before the maximum distance does
		float EdgeFade(float distance) const;
		bool operator==(const AudioSpatial&) const = default;
	};

	inline float AudioSpatial::EdgeFade(float distance) const {
		if (Rolloff == AudioRolloff::None || Rolloff == AudioRolloff::Linear) return 1.0f;
		return std::clamp((MaxDistance - distance) / std::max(MaxDistance * 0.2f, 0.01f), 0.0f, 1.0f);
	}

	// The curves of miniaudio (ma_attenuation_*), which is what plays them
	inline float AudioSpatial::Gain(float distance) const {
		if (!Enabled || Rolloff == AudioRolloff::None) return 1.0f;
		const float nearest = std::max(MinDistance, 0.01f), farthest = std::max(MaxDistance, MinDistance + 0.01f);
		const float d = std::clamp(distance, nearest, farthest);
		float gain = 1.0f;
		if (Rolloff == AudioRolloff::Linear) gain = 1.0f - RolloffFactor * (d - nearest) / (farthest - nearest);
		else if (Rolloff == AudioRolloff::Exponential) gain = std::pow(d / nearest, -RolloffFactor);
		else gain = nearest / (nearest + RolloffFactor * (d - nearest));
		return std::clamp(gain, 0.0f, 1.0f) * EdgeFade(distance);
	}

	// As they are written in the files that have one (a map with its keys)
	void WriteSpatial(YAML::Emitter& out, const AudioSpatial& spatial);
	void ReadSpatial(const YAML::Node& node, AudioSpatial& spatial);

	class AudioAsset {
	public:
		enum class PlayMode { Random = 0, Shuffle, Sequence };
		struct Clip { std::string Path; float Weight = 1.0f; float Volume = 1.0f; std::string Switch; AudioSlice Slice; };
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

		// The sound graph (nodes of SoundGraph.h). Null: the clips above
		std::shared_ptr<Graph::NodeGraph> Nodes;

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
		// Name of a distance of the project (AudioMixer::Attenuations), instead of Spatial. Ask AudioEngine::SpatialOf
		std::string Attenuation;

		std::string Name;
		std::filesystem::path Path;

		// Index of the next clip (-1 = none)
		int PickClip(const std::string& switchValue = {});
		// The graph ready to run (null without one). Compiled again when the graph changes
		std::shared_ptr<Sound::Program> GetProgram() const;
		// The same as the list of clips, made with nodes: to go on from there
		void MakeGraph();
		// A file that stands for it (its waveform, its length). Empty: it has none
		std::string FirstFile() const;
		bool Save() const;
		// The settings as saved in the file (undo, comparisons); FromText keeps Path and Name
		std::string ToText() const;
		bool FromText(const std::string& text);

		// .luaudio or any audio file (an asset with that only clip). Cached, reloaded when the file changes.
		static Ref<AudioAsset> GetOrLoad(const std::filesystem::path& path);
		// The changes made here are thrown away: the next GetOrLoad reads the file
		void Forget() { m_Time = {}; }
		static Ref<AudioAsset> CreateNew(const std::filesystem::path& path, const std::vector<std::string>& clips = {});
		// Absolute path of a stored one (relative to the active project)
		static std::filesystem::path Resolve(const std::string& stored);
		static std::string MakeRelative(const std::filesystem::path& path);
		static bool IsAudioFile(const std::string& extension);     // ".wav"...
		static const std::vector<std::string>& Extensions();
		static constexpr const char* Extension = ".luaudio";

	private:
		bool Load();
		mutable std::filesystem::file_time_type m_Time{};   // of the file when it was read or saved
		int m_Last = -1;
		std::vector<int> m_Bag;
		mutable std::shared_ptr<Sound::Program> m_Program;
		mutable uint64_t m_ProgramVersion = 0;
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
