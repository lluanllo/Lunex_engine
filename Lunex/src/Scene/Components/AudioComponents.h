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

	// A place with a sound of its own ("Audio Zone" in the editor). While the listener is inside, its ambience plays
	// and the bus gets its reverb. Turned with its entity; its scale does not count
	struct AudioReverbZoneComponent {
		enum class Shape { Sphere = 0, Box };
		int Form = static_cast<int>(Shape::Sphere);
		glm::vec3 Size{ 10.0f, 4.0f, 10.0f };   // of the box, whole
		int Priority = 0;                 // a higher one covers the others: the house in the forest
		std::string Ambience;             // sound that plays inside, without a place and in a loop
		float AmbienceVolume = 1.0f;

		std::string Bus = "SFX";
		float Radius = 8.0f;
		float Falloff = 3.0f;
		float Wet = 0.45f;
		float Room = 0.75f;
		float Damp = 0.4f;
	};
#define LNX_AUDIO_ZONE_FIELDS(F) F(Form) F(Size) F(Priority) F(Ambience) F(AmbienceVolume) F(Bus) F(Radius) F(Falloff) F(Wet) F(Room) F(Damp)

	// Moves a game parameter with something of the scene, without a script: layers of music, modulations of sounds and
	// the mixer follow it. From 0 to 1. Several with one global parameter: the highest is used
	struct AudioParameterComponent {
		enum class Source { Threat = 0, Distance, Speed, Hour };
		std::string Parameter = "Intensity";
		Source From = Source::Threat;     // Threat: how many entities with Perception know about this one
		float Zero = 0.0f, One = 3.0f;    // what gives 0 and what gives 1 (One can be the lower). Hour: from, to
		float Rise = 1.0f, Fall = 6.0f;   // seconds from 0 to 1, and back
		bool Global = true;               // else only for the sounds of this entity

		// Runtime
		float Raw = 0.0f, Value = 0.0f;
		float Test = -1.0f;               // the editor tries a value, >= 0
		glm::vec3 Last{ 0.0f };
		bool Known = false;
	};
#define LNX_AUDIO_PARAMETER_FIELDS(F) F(Parameter) F(Zero) F(One) F(Rise) F(Fall) F(Global)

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
