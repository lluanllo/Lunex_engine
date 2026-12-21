#pragma once

/**
 * @file AudioComponents.h
 * @brief Sound sources, the listener, reverb zones and the music of the scene.
 */

#include <glm/glm.hpp>
#include <string>

namespace Lunex {

	// ========================================================================
	// AUDIO
	// ========================================================================

	// Plays a sound: a .luaudio asset, an audio file or an event name (Wwise or .luaudio)
	struct AudioSourceComponent {
		std::string Source;
		bool PlayOnStart = true;
		bool Mute = false;
		float Volume = 1.0f;              // on top of the asset's
		float Pitch = 1.0f;

		bool Override = false;            // the values below instead of the asset's
		bool Loop = false;
		std::string Bus = "SFX";
		bool Spatial = true;
		int Rolloff = 0;                  // inverse, linear, exponential, none
		float MinDistance = 1.0f;
		float MaxDistance = 40.0f;
		float RolloffFactor = 1.0f;
		float Doppler = 1.0f;
		float ConeInner = 360.0f;
		float ConeOuter = 360.0f;
		float ConeOuterGain = 0.2f;
		bool Occlusion = false;

		// Runtime. Copies of the component do not share the voice
		struct VoiceHandle {
			uint64_t ID = 0;
			VoiceHandle() = default;
			VoiceHandle(const VoiceHandle&) {}
			VoiceHandle& operator=(const VoiceHandle&) { return *this; }
			VoiceHandle(VoiceHandle&& o) noexcept : ID(o.ID) { o.ID = 0; }
			VoiceHandle& operator=(VoiceHandle&& o) noexcept { ID = o.ID; o.ID = 0; return *this; }
		} Voice;
		bool Started = false;
	};
#define LNX_AUDIO_SOURCE_FIELDS(F) F(Source) F(PlayOnStart) F(Mute) F(Volume) F(Pitch) F(Override) F(Loop) F(Bus) F(Spatial) F(Rolloff) F(MinDistance) F(MaxDistance) \
	F(RolloffFactor) F(Doppler) F(ConeInner) F(ConeOuter) F(ConeOuterGain) F(Occlusion)

	// Where the game is heard from (the primary camera without one)
	struct AudioListenerComponent {
		bool Active = true;
	};
#define LNX_AUDIO_LISTENER_FIELDS(F) F(Active)

	// Adds reverb to a bus while the listener is inside
	struct AudioReverbZoneComponent {
		std::string Bus = "SFX";
		float Radius = 8.0f;
		float Falloff = 3.0f;
		float Wet = 0.45f;
		float Room = 0.75f;
		float Damp = 0.4f;
	};
#define LNX_AUDIO_ZONE_FIELDS(F) F(Bus) F(Radius) F(Falloff) F(Wet) F(Room) F(Damp)

	// Plays a dynamic music asset (.lumusic) when the game starts. The music is global: one at a time
	struct MusicComponent {
		std::string Music;
		bool PlayOnStart = true;
		std::string Section;              // empty = the state's, else the asset's start
		float FadeIn = 1.0f;
		bool StopOnDestroy = false;       // else it keeps playing when the entity is destroyed
		float FadeOut = 1.0f;

		bool Started = false;             // runtime
	};
#define LNX_MUSIC_FIELDS(F) F(Music) F(PlayOnStart) F(Section) F(FadeIn) F(StopOnDestroy) F(FadeOut)

}
