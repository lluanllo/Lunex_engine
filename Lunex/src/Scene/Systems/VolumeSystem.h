#pragma once

/**
 * @file VolumeSystem.h
 * @brief Drifts the noise of every VolumeComponent, and moves the time of the World (its hour, the wind of its
 * clouds), while the scene plays or simulates (in Edit mode they stay still, so a path traced view can keep accumulating).
 */

#include "Scene/Core/ISceneSystem.h"

#include <string>

namespace Lunex {

	class VolumeSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnUpdate(Timestep ts, SceneMode mode) override;
		bool IsActiveInMode(SceneMode mode) const override { return mode == SceneMode::Play || mode == SceneMode::Simulate; }

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Animation; }

	private:
		SceneContext* m_Context = nullptr;
		uint64_t m_Thundered = 0;   // the last lightning whose thunder is on its way
		static inline std::string s_Name = "VolumeSystem";
	};

}
