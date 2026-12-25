#pragma once

/**
 * @file AudioSystem.h
 * @brief Plays the AudioSource components of a running scene, moves the listener, reverb zones, music
 */

#include "Scene/Core/ISceneSystem.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <string>
#include <unordered_map>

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

	private:
		struct Tracked { uint64_t Voice = 0; glm::vec3 Last{ 0.0f }; bool HasLast = false; };
		std::unordered_map<entt::entity, Tracked> m_Tracked;
		glm::vec3 m_ListenerLast{ 0.0f };
		bool m_ListenerHasLast = false;
		bool m_Running = false;
		entt::entity m_MusicOwner = entt::null;   // Music component that started the music
		bool m_MusicStopOnDestroy = false;
		float m_MusicFadeOut = 1.0f;
		static inline std::string s_Name = "AudioSystem";
	};

}
