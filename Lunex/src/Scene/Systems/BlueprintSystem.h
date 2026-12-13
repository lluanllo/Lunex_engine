#pragma once

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Core/Core.h"

#include <glm/glm.hpp>

#include <map>

namespace Lunex {

	/**
	 * @class BlueprintSystem
	 * @brief Runs the visual scripts (ScriptComponent::BlueprintPath) in Play mode.
	 */
	class BlueprintSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Script; }

	private:
		struct Contact { glm::vec3 Point{ 0.0f }, Normal{ 0.0f }; };
		void UpdateCollisions();

		std::map<std::pair<uint32_t, uint32_t>, Contact> m_Contacts;   // touching now (entity handles)
		bool m_Running = false;
		static inline std::string s_Name = "BlueprintSystem";
	};

} // namespace Lunex
