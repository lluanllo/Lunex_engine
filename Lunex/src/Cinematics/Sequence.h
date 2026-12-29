#pragma once

/**
 * @file Sequence.h
 * @brief A cinematic (.lusequence): what happens to the entities of a scene along a time line.
 *
 * Tracks hang from the Bindings (the entities it moves, by their place in the scene and by name) or
 * from the sequence itself (camera cuts, subtitles, the fade of the screen). A track has curves (one per
 * channel of its property, the F-Curves of the Animation Editor) or sections (a clip, a sound, a shot).
 *
 * Time is in frames of FrameRate. SequencePlayer.h plays it.
 */

#include "Animation/Curves/FCurve.h"
#include "Core/Core.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::Cinematics {

	inline constexpr const char* SequenceExtension = ".lusequence";

	// (by name in the files)
	enum class TrackType : uint8_t { Property = 0, Camera, Animation, Audio, Event, Subtitle };
	const char* TrackTypeName(TrackType type);

	struct Section {
		uint32_t ID = 0;
		float Start = 0.0f, End = 30.0f;          // Event: only Start
		float BlendIn = 0.0f, BlendOut = 0.0f;    // frames

		uint32_t Camera = 0;                      // Camera: the binding seen through
		std::string Asset;                        // Animation: clip. Audio: sound. Event: its name
		std::string Text;                         // Subtitle, Event
		std::string Speaker;                      // Subtitle
		glm::vec4 Value{ 0.0f };                  // Event
		float Offset = 0.0f;                      // Animation, Audio: where it starts (seconds of the clip)
		float Rate = 1.0f;                        // Animation, Audio
		float Volume = 1.0f;                      // Audio
		bool Loop = false;                        // Animation, Audio
		bool Everyone = false;                    // Event: not only to its entity
		bool Always = false;                      // Event: also when the player skips over it

		float Length() const { return End - Start; }
		// 0..1 by its blends
		float WeightAt(float frame) const;
	};

	struct Track {
		uint32_t ID = 0;
		TrackType Type = TrackType::Property;
		uint32_t Binding = 0;                     // 0: of the sequence
		std::string Property;                     // SequenceProperties.h
		std::string Param;                        // what of it ("Smile" of Shape Key)
		bool Muted = false;
		std::vector<Anim::FCurve> Curves;         // one per channel; without keys: not animated
		std::vector<Section> Sections;            // by Start

		bool HasKeys() const;
		void SortSections();
		Section* Find(uint32_t section);
		const Section* At(float frame) const;     // the section at a frame
	};

	struct Binding {
		uint32_t ID = 0;
		std::string Name;                         // also how it is found when the entity is not there
		uint64_t Entity = 0;                      // UUID in the scene
	};

	class Sequence {
	public:
		std::string Name;
		std::filesystem::path Path;
		float FrameRate = 30.0f;
		float Length = 150.0f;                    // frames
		std::vector<Binding> Bindings;
		std::vector<Track> Tracks;

		float Seconds() const { return Length / FrameRate; }

		uint32_t NewID() { return m_NextID++; }
		Binding* FindBinding(uint32_t id);
		const Binding* FindBinding(uint32_t id) const { return const_cast<Sequence*>(this)->FindBinding(id); }
		Binding* FindBinding(const std::string& name);
		Binding& AddBinding(const std::string& name, uint64_t entity);      // the one it has, if any
		void RemoveBinding(uint32_t id);                                     // and its tracks

		Track* FindTrack(uint32_t id);
		Track* FindTrack(uint32_t binding, const std::string& property, const std::string& param = {});
		Track* FindTrack(uint32_t binding, TrackType type);
		Track& AddTrack(uint32_t binding, TrackType type, const std::string& property = {}, const std::string& param = {});
		void RemoveTrack(uint32_t id);
		Section& AddSection(Track& track, float start, float end);

		// Where a channel goes at a frame. Keys of on/off values hold until the next one
		static void SetKey(Track& track, int channel, float frame, float value, bool steps,
			Anim::Interpolation interpolation = Anim::Interpolation::Bezier);

		bool Save();
		// Everything but the path, and back into this same object (undo history)
		std::string ToText() const;
		void FromText(const std::string& text);
		static Ref<Sequence> Load(const std::filesystem::path& path);
		// Cached by path, read again when the file changes
		static Ref<Sequence> GetOrLoad(const std::filesystem::path& path);
		// The changes made here are thrown away: the next GetOrLoad reads the file
		void Forget() { m_LoadedTime = {}; }
		static Ref<Sequence> CreateNew(const std::filesystem::path& path);

	private:
		uint32_t m_NextID = 1;
		std::filesystem::file_time_type m_LoadedTime{};
	};

}
