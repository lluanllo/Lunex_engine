#pragma once

/**
 * @file GameplaySystem.h
 * @brief Before scripts and blueprints run: what started and stopped touching since the last frame
 * (collisions and triggers) and what the player uses (Gameplay/Interaction.h).
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"

#include <glm/glm.hpp>

#include <map>

namespace Lunex {

	class GameplaySystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Script) - 5); }

	private:
		struct Contact { glm::vec3 Point{ 0.0f }, Normal{ 0.0f }; bool Trigger = false; };
		void UpdateContacts();
		bool Listens(entt::entity e) const;

		SceneContext* m_Context = nullptr;
		std::map<std::pair<uint32_t, uint32_t>, Contact> m_Contacts;   // touching now (entity handles, the lower first)
		bool m_Running = false;
		static inline std::string s_Name = "GameplaySystem";
	};

}
