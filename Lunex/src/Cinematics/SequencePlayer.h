#pragma once

/**
 * @file SequencePlayer.h
 * @brief Plays a sequence on a scene. In a game it belongs to a SequenceComponent (SequenceSystem); the
 * Sequencer of the editor has one to preview, that shows everything but changes nothing for good:
 * it remembers every value it writes over, and Restore puts them back.
 */

#include "Cinematics/Sequence.h"
#include "Cinematics/SequenceProperties.h"
#include "Core/UUID.h"
#include "Scene/Entity.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Lunex {
	class Scene;
	struct CameraComponent;
}

namespace Lunex::Cinematics {

	// What a camera sees, to blend between two
	struct CameraShot {
		glm::vec3 Position{ 0.0f };
		glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
		float FieldOfView = glm::radians(45.0f);
		float FocusDistance = 10.0f, FStop = 2.8f;
		bool DepthOfField = false;

		static CameraShot Of(Scene& scene, Entity camera);
		static CameraShot Mix(const CameraShot& a, const CameraShot& b, float t);
	};

	// The camera a sequence looks through now. From: it comes from there (Blend below 1)
	struct CameraCut {
		Entity Camera, From;
		float Blend = 1.0f;
		explicit operator bool() const { return static_cast<bool>(Camera); }
	};

	class SequencePlayer {
	public:
		// preview: no events, no time scale, no camera changes; the sounds are editor auditions
		explicit SequencePlayer(Ref<Sequence> sequence, bool preview = false) : m_Sequence(std::move(sequence)), m_Preview(preview) {}

		const Ref<Sequence>& Get() const { return m_Sequence; }

		// ---- Playback
		float Speed = 1.0f;
		bool Loop = false;

		void Play();                              // from the start when it was at the end
		void Pause();
		bool IsPlaying() const { return m_Playing; }
		float Frame() const { return m_Frame; }
		// The screen, the time and the sounds follow; the events in between do not happen
		void Seek(Scene& scene, float frame);
		// One frame of the game. True when it got to the end now
		bool Update(Scene& scene, float dt);
		// To the last frame, with the events marked Always
		void Skip(Scene& scene);

		// Writes the values of the current frame again (the editor, every frame)
		void Apply(Scene& scene);
		// Puts back every value it wrote over
		void Restore(Scene& scene);
		// Lets go of the animations, the sounds, the screen, the time and the camera. Values stay
		void Release(Scene& scene);

		// ---- Camera. In a game, after everything has moved
		CameraCut Cut(Scene& scene);
		void ApplyCamera(Scene& scene);

		// ---- Entities
		// Another entity for a binding, while this plays ({}: the one of the sequence)
		void Bind(const std::string& binding, Entity entity);
		Entity EntityOf(Scene& scene, uint32_t binding);

		const ScreenState& Screen() const { return m_Screen; }
		bool UsesScreen() const { return m_UsesScreen; }

		// ---- The editor: values it wrote that are different now were changed by the user
		struct Change { uint32_t Track = 0; int Channel = 0; float Value = 0.0f; };
		std::vector<Change> TakeChanges(Scene& scene);
		// A value of a channel without keys is not of the sequence: it becomes the one of the scene
		void Keep(uint32_t track, int channel, float value);
		// Shown in place of the curves until the time moves
		void Hold(uint32_t track, int channel, float value) { m_Held[Key(track, channel)] = value; }
		const float* Held(uint32_t track, int channel) const { const auto it = m_Held.find(Key(track, channel)); return it != m_Held.end() ? &it->second : nullptr; }
		void Release(uint32_t track, int channel) { m_Held.erase(Key(track, channel)); }

	private:
		struct Written {
			uint64_t Entity = 0;
			std::string Property, Param;
			uint32_t Track = 0;
			float Before[4] = {}, Now[4] = {};
			bool Applied = false;
		};
		static uint64_t Key(uint32_t track, int channel) { return (static_cast<uint64_t>(track) << 8) | static_cast<uint64_t>(channel & 0xFF); }

		void ApplyValues(Scene& scene);
		void ApplyScreen();
		void ApplyAnimations(Scene& scene);
		void ApplySounds(Scene& scene, bool jumped);
		void FireEvents(Scene& scene, float from, float to, bool onlyAlways);
		void StopSounds(float fade);
		void SetTimeScale(float scale);

		Ref<Sequence> m_Sequence;
		bool m_Preview = false;
		bool m_Playing = false, m_Fresh = true;   // Fresh: nothing has happened yet, not even frame 0
		bool m_Jumped = false;
		float m_Frame = 0.0f;

		std::unordered_map<std::string, uint64_t> m_Bound;
		std::unordered_map<uint32_t, uint64_t> m_Found;
		std::vector<Written> m_Written;
		std::unordered_map<uint64_t, float> m_Held;
		std::unordered_set<uint64_t> m_Animated;
		std::unordered_map<uint32_t, uint64_t> m_Sounds;   // section, voice
		ScreenState m_Screen;
		bool m_UsesScreen = false;

		float m_TimeScale = 1.0f, m_TimeBefore = 1.0f;     // the one it set; the one there was
		bool m_UsesTime = false;

		bool m_HasCamera = false;
		uint64_t m_GameCamera = 0, m_BlendCamera = 0;
	};

}
