#pragma once

#include "Core/Core.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"

#include <entt.hpp>

#include <map>
#include <memory>
#include <set>
#include <string>

namespace Lunex {

	class Entity;
	namespace Cinematics { class SequencePlayer; }

	/**
	 * @class SequenceSystem
	 * @brief Plays the sequences (SequenceComponent) in Play mode: after the scripts, so what a cinematic
	 * moves is where it says, and before the characters and the physics.
	 */
	class SequenceSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimePrepare(SceneMode mode) override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Script) + 50); }

		// The cameras of the cuts, once everything has moved
		void UpdateCameras();

		// ---- From the game. False: the entity has no sequence (or its file is missing)
		static bool Play(Entity entity, bool fromStart);
		static bool Pause(Entity entity);
		static bool Stop(Entity entity);      // no "finished" event
		static bool Skip(Entity entity);      // to its end
		static bool IsPlaying(Entity entity);
		// Null when there is none
		static Cinematics::SequencePlayer* Of(Entity entity);
		// A new entity that plays a file once and goes away
		static Entity PlayFile(Scene& scene, const std::string& path);

	private:
		struct Runtime;
		static std::shared_ptr<Runtime> Get(Entity entity);
		// The player of an entity, made when it has none or its sequence is another one
		std::shared_ptr<Runtime> Prepare(entt::entity entity);
		void Finish(entt::entity entity, Runtime& runtime);

		std::map<entt::entity, std::shared_ptr<Runtime>> m_Live;
		bool m_Running = false;
		std::set<std::string> m_Missing;      // files already said to be missing
		static inline std::string s_Name = "SequenceSystem";
	};

	class SequenceCameraSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnUpdate(Timestep ts, SceneMode mode) override;
		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Audio) - 50); }

	private:
		static inline std::string s_Name = "SequenceCameraSystem";
	};

}
