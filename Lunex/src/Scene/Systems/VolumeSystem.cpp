#include "stpch.h"
#include "VolumeSystem.h"

#include "Scene/Components.h"
#include "Scene/Core/SceneContext.h"

namespace Lunex {

	void VolumeSystem::OnUpdate(Timestep ts, SceneMode) {
		if (!m_Context || !m_Context->Registry) return;
		const float dt = static_cast<float>(ts);
		for (auto e : m_Context->Registry->view<VolumeComponent>()) {
			auto& volume = m_Context->Registry->get<VolumeComponent>(e);
			// Wrapped far away: the noise repeats nowhere near, and floats keep their precision
			volume.NoiseOffset = glm::mod(volume.NoiseOffset + volume.NoiseVelocity * dt, glm::vec3(4096.0f));
		}
		for (auto e : m_Context->Registry->view<VolumetricCloudsComponent>()) {
			auto& clouds = m_Context->Registry->get<VolumetricCloudsComponent>(e);
			clouds.WindOffset += clouds.Wind * dt;
			// Wrapped far away (keeping the sign, so a wind blowing backwards does not jump at the start)
			clouds.WindOffset -= glm::trunc(clouds.WindOffset / 1048576.0f) * 1048576.0f;
		}
	}

}
