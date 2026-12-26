#pragma once

/**
 * @file GasSystem.h
 * @brief Moves the time of the gas domains and of the sources that feed them. The voxels are the renderer's
 * (Renderer/Vulkan/SceneRenderer/Gas).
 */

#include "Scene/Core/ISceneSystem.h"

#include <string>

namespace Lunex {

	class GasSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnUpdate(Timestep ts, SceneMode mode) override;
		bool IsActiveInMode(SceneMode mode) const override { return mode != SceneMode::Paused; }

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Animation; }

	private:
		SceneContext* m_Context = nullptr;
		static inline std::string s_Name = "GasSystem";
	};

}
