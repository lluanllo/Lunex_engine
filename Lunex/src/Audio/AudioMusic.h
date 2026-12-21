#pragma once

/**
 * @file AudioMusic.h
 * @brief Dynamic music: a .lumusic asset and the player of the game's music
 *
 * A music asset has a tempo and sections. A section is a group of layers (stems) that start on the
 * same sample and loop together; each layer can follow a game parameter (vertical remix: the
 * "Intensity" parameter brings in the drums). Changing section waits for the next beat, bar or the
 * end of the section (the transitions table), crossfades and can play a bridge clip in between.
 * Stingers are short clips played on the next beat or bar. When the asset follows a state group,
 * AudioEngine::SetState(group, "Combat") moves the music to the section "Combat".
 *
 * Scheduling uses the engine clock, so layers and transitions are exact to the sample.
 */

#include "Core/Core.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	enum class MusicSync { Immediate = 0, Beat, Bar, End };

	struct MusicLayer {
		std::string Name;
		std::string Clip;              // audio file, relative to the assets
		float Volume = 1.0f;
		std::string Parameter;         // empty = always at Volume
		float InMin = 0.0f, InMax = 1.0f;   // parameter range that fades the layer from silent to Volume
		float Fade = 1.0f;             // seconds to follow the parameter
	};

	struct MusicSection {
		std::string Name;
		std::vector<MusicLayer> Layers;   // the first one sets the length of the section
		bool Loop = true;
		std::string Next;                 // without Loop: the section that follows when it ends
	};

	struct MusicTransition {
		std::string From = "*", To = "*";   // section names, "*" = any
		MusicSync Sync = MusicSync::Bar;
		float Fade = 1.0f;                  // crossfade seconds
		std::string Clip;                   // bridge played between both, optional
	};

	struct MusicStinger {
		std::string Name;
		std::string Clip;
		MusicSync Sync = MusicSync::Beat;
		float Volume = 1.0f;
	};

	class MusicAsset {
	public:
		float Tempo = 120.0f;             // beats per minute
		int BeatsPerBar = 4;
		std::string Bus = "Music";
		float Volume = 1.0f;
		std::string StateGroup;           // follows this state: its value is the section
		std::string Start;                // first section, empty = the first one
		std::vector<MusicSection> Sections;
		std::vector<MusicTransition> Transitions;   // the first match wins, else Sync Bar / Fade 1
		std::vector<MusicStinger> Stingers;

		std::string Name;
		std::filesystem::path Path;

		int FindSection(const std::string& name) const;
		const MusicStinger* FindStinger(const std::string& name) const;
		MusicTransition TransitionFor(const std::string& from, const std::string& to) const;
		float BeatLength() const { return 60.0f / std::max(Tempo, 1.0f); }
		float BarLength() const { return BeatLength() * static_cast<float>(std::max(BeatsPerBar, 1)); }

		bool Save() const;
		std::string ToText() const;
		bool FromText(const std::string& text);

		// Cached, reloaded when the file changes
		static Ref<MusicAsset> GetOrLoad(const std::filesystem::path& path);
		static Ref<MusicAsset> CreateNew(const std::filesystem::path& path);
		static constexpr const char* Extension = ".lumusic";

	private:
		std::filesystem::file_time_type m_Time{};
	};

	struct MusicStatus {
		bool Playing = false;
		std::string Music, Section, Next;   // Next: the section it is going to
		double Position = 0.0;              // seconds since the section started
		int Bar = 0, Beat = 0;              // since the section started, from 0
		float Tempo = 120.0f;
		int Loops = 0;                      // times the section looped
	};

	// The game's music: one at a time
	class AudioMusic {
	public:
		// Starts a .lumusic (stops the one playing). `section` empty = the state's, else Start
		static bool Play(const std::filesystem::path& music, float fadeIn = 1.0f, const std::string& section = {}, bool preview = false);
		static void Stop(float fade = 1.0f);
		// Goes to a section by the transitions table; `sync` >= 0 overrides its sync
		static bool GoTo(const std::string& section, int sync = -1);
		static bool PlayStinger(const std::string& name);
		static void SetVolume(float volume);   // on top of the asset's

		static MusicStatus GetStatus();
		static Ref<MusicAsset> GetMusic();

		// ---- Called by AudioEngine ----
		static void Update(float dt);
		static void OnState(const std::string& group, const std::string& value);
		// Its voices were removed (StopAll): game music unless `onlyPreviews`, previews when `previews`
		static void Forget(bool previews, bool onlyPreviews = false);
	};

}
