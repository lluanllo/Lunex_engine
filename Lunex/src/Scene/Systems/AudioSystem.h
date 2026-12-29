#pragma once

/**
 * @file AudioSystem.h
 * @brief Plays the AudioSource components of a running scene, moves the listener, reverb zones, music
 */

#include "Audio/AudioAsset.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Systems/NatureSounds.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	struct AudioSourceComponent;
	class Entity;

	class AudioSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override;
		void OnRuntimePrepare(SceneMode mode) override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;
		void OnSceneEvent(const SceneSystemEvent&) override {}

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Audio; }
		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play || mode == SceneMode::Simulate || mode == SceneMode::Paused; }

		// Starts the component's sound (stops the one it was playing). Returns its voice
		static uint64_t Play(Entity entity);
		static void Stop(Entity entity, float fade = -1.0f);
		// How a source is heard from its place: its own settings, else those of its asset
		static AudioSpatial SpatialOf(const AudioSourceComponent& source);
		static void SetSpatial(AudioSourceComponent& source, const AudioSpatial& spatial);
		// Override on, starting from what its asset says: it sounds the same until something is changed
		static void TakeOwnSettings(AudioSourceComponent& source);

		// The scene heard without playing it, from `listener` (world transform): what plays on start, the music and
		// the reverb zones, following every change made to them. Once per frame; there are no colliders, so nothing is muffled
		void Audition(const glm::mat4& listener, float dt);
		void EndAudition();

	private:
		struct Tracked { uint64_t Voice = 0; glm::vec3 Last{ 0.0f }; bool HasLast = false; std::string Setup; };
		void Begin();
		glm::vec3 Listen(const glm::mat4& listener, float dt);
		void UpdateSources(float dt);
		void UpdateMusic();
		void UpdateZones(const glm::vec3& ear, float dt);
		void UpdateParameters(const glm::vec3& ear, float dt);
		void ClearPlace();   // no zone, no parameter of a component
		void RestartChanged();
		std::unordered_map<entt::entity, Tracked> m_Tracked;
		glm::vec3 m_ListenerLast{ 0.0f };
		bool m_ListenerHasLast = false;
		bool m_Running = false, m_Auditioning = false;
		entt::entity m_MusicOwner = entt::null;   // Music component that started the music
		bool m_MusicStopOnDestroy = false;
		float m_MusicFadeOut = 1.0f;
		std::string m_MusicSetup;                 // audition
		std::vector<std::string> m_ZoneBuses;     // the ones with the reverb of a zone
		struct Ambience { uint64_t Voice = 0; std::string Source; float Weight = 0.0f; };
		std::unordered_map<entt::entity, Ambience> m_Ambiences;   // the zones that sound
		NatureSounds m_Nature;                    // fire, blasts and water
		std::vector<std::string> m_Driven;        // global parameters that a component moves
		static inline std::string s_Name = "AudioSystem";
	};

}
