#pragma once

/**
 * @file PluginSystem.h
 * @brief A playing scene tells the project's plugins (Plugins/PluginManager.h): OnSceneStart,
 * OnUpdate every frame (priority 99, just before the scripts) and OnSceneStop.
 */

#include "Plugins/PluginManager.h"
#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"

namespace Lunex {

	class PluginSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode) override { Plugins::SceneStart(); }
		void OnRuntimeStop() override { Plugins::SceneStop(); }
		void OnUpdate(Timestep ts, SceneMode mode) override { if (mode == SceneMode::Play) Plugins::SceneUpdate(static_cast<float>(ts)); }

		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play || mode == SceneMode::Paused; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(99); }

	private:
		static inline std::string s_Name = "PluginSystem";
	};

}
