#include "stpch.h"
#include "VolumeSystem.h"

#include "Audio/AudioEngine.h"
#include "Renderer/Sky/Lightning.h"
#include "Scene/Components.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/World/World.h"

namespace Lunex {

	namespace {
		// Heard when the sound gets here: a crack from near, a long roll from far
		void Thunder(const LightningStrike& strike) {
			const float loud = WorldClouds::Get().Params.Thunder * std::min(strike.Power, 2.0f);
			if (loud <= 0.0f || !AudioEngine::Init()) return;
			const glm::vec3 ear = AudioEngine::GetListenerPosition();
			// (from the nearest bit of the bolt)
			const glm::vec3 along = strike.Foot - strike.At;
			const float at = strike.Bolt ? glm::clamp(glm::dot(ear - strike.At, along) / std::max(glm::dot(along, along), 1.0f), 0.0f, 1.0f) : 0.0f;
			const glm::vec3 from = strike.At + along * at;
			const float distance = glm::length(from - ear);
			if (distance > 15000.0f) return;
			AudioPlayParams params;
			params.Position = from;
			params.Volume = loud;
			AudioSpatial spatial;
			spatial.Enabled = true;
			spatial.MinDistance = 900.0f;
			spatial.MaxDistance = 16000.0f;
			spatial.Doppler = 0.0f;
			params.Spatial = spatial;
			params.Pitch = 0.9f + 0.2f * static_cast<float>(strike.Seed % 97u) / 96.0f;
			params.StartAt = AudioEngine::GetClock() + static_cast<uint64_t>(distance / Lightning::kSpeedOfSound * static_cast<float>(AudioEngine::GetSampleRate())) + 1;
			AudioEngine::Play(distance < 2500.0f ? "Thunder.synth" : "DistantThunder.synth", params);
		}
	}

	void VolumeSystem::OnUpdate(Timestep ts, SceneMode) {
		if (!m_Context || !m_Context->Registry) return;
		const float dt = static_cast<float>(ts);
		WorldLightning::Get().Eye = AudioEngine::GetListenerPosition();
		World::Get().Advance(dt);
		if (const LightningStrike* strike = WorldLightning::Now(); strike && strike->Age >= 0.0f && strike->ID != m_Thundered) {
			m_Thundered = strike->ID;
			Thunder(*strike);
		}
		for (auto e : m_Context->Registry->view<VolumeComponent>()) {
			auto& volume = m_Context->Registry->get<VolumeComponent>(e);
			// Wrapped far away: the noise repeats nowhere near, and floats keep their precision
			volume.NoiseOffset = glm::mod(volume.NoiseOffset + volume.NoiseVelocity * dt, glm::vec3(4096.0f));
		}
	}

}
