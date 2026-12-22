#pragma once

/**
 * @file NetworkSystem.h
 * @brief A running scene in the multiplayer session (Network/NetSession.h).
 *
 * NetworkReceiveSystem (90): before gameplay and scripts, what arrived: players, spawns,
 * variables, events for the scripts, and the objects the network moves, interpolated.
 * NetworkSendSystem (480): once everything moved, what this machine tells the others.
 * Both run while the game is paused: the other players don't wait.
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"

namespace Lunex {

	class NetworkReceiveSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play || mode == SceneMode::Paused; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(90); }

	private:
		bool m_Running = false;
		static inline std::string s_Name = "NetworkReceiveSystem";
	};

	class NetworkSendSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play || mode == SceneMode::Paused; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(480); }

	private:
		static inline std::string s_Name = "NetworkSendSystem";
	};

}
