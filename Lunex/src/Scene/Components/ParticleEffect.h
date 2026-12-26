#pragma once

/**
 * @file ParticleEffect.h
 * @brief The particle emitters a geometry node graph makes, running on an entity. Each one is simulated and drawn as a
 * ParticleSystemComponent that no entity has.
 */

#include "ParticleComponents.h"

#include <memory>
#include <optional>
#include <vector>

namespace Lunex {

	namespace Geo { struct ParticleEmitter; }

	class ParticleEffect {
	public:
		using Description = std::shared_ptr<const std::vector<Geo::ParticleEmitter>>;

		ParticleEffect() = default;
		ParticleEffect(ParticleEffect&&) = default;
		ParticleEffect& operator=(ParticleEffect&&) = default;
		// A copy (play mode, undo, duplicate) has the same emitters and no particles yet
		ParticleEffect(const ParticleEffect& other) : m_Description(other.m_Description) {}
		ParticleEffect& operator=(const ParticleEffect& other) { if (this != &other) *this = ParticleEffect(other); return *this; }

		// Null: no emitters. Those that were there before (same node) go on with their particles
		void Set(Description description) { m_Description = std::move(description); }
		bool HasEmitters() const { return static_cast<bool>(m_Description); }
		// Makes the emitters that are not there yet; new ones play if `playing`
		void Sync(bool playing);
		const std::vector<std::unique_ptr<ParticleSystemComponent>>& Emitters() const { return m_Emitters; }

		void Play();
		void Stop();
		void Emit(int count);          // of each emitter
		void SetRate(float rate);      // of all of them together, each keeps its share
		void Restart();                // no particles, from the beginning
		size_t CountAlive() const;
		bool IsPlaying() const;
		// Seconds until the last particle born now is gone
		float LongestLife() const;

		float Idle = 0.0f;             // seconds since nothing plays (the editor starts it again)

	private:
		void ShareRate();

		Description m_Description, m_Made;
		std::vector<std::unique_ptr<ParticleSystemComponent>> m_Emitters;
		std::vector<uint64_t> m_Keys;
		// Asked before the emitters were there
		std::optional<bool> m_Playing;
		std::optional<float> m_Rate;
		int m_PendingEmit = 0;
	};

}
