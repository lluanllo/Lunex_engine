#pragma once

/**
 * @file Lightning.h
 * @brief The lightning of the volumetric clouds: when and where each one is, and how bright at every moment.
 *
 * A storm is a function of its clock (State::Phase, one unit per strike) and of the clouds: the players of a network
 * game that are near one another see the same one. The renderer reads Now(), also the strike that comes next: it gets ready what its light
 * does inside the clouds before it is seen. Scene/Systems/VolumeSystem moves the clock and makes the thunder.
 */

#include "Renderer/Sky/SkyState.h"

#include <cstdint>
#include <deque>
#include <optional>

namespace Lunex {

	struct LightningStrike {
		uint64_t ID = 0;             // another one for each strike
		glm::vec3 At{ 0.0f };        // inside the clouds, world
		glm::vec3 Foot{ 0.0f };      // where the bolt ends
		bool Bolt = false;           // false: it stays inside the clouds
		float Age = -1.0f;           // seconds since it began; below 0: it is about to
		float Power = 1.0f;
		uint32_t Seed = 0;

		// 0 to 1: the strokes that follow each other along the same path
		float Brightness() const;
	};

	namespace Lightning {
		constexpr float kLongest = 0.9f;        // seconds until the last stroke has faded
		constexpr float kMostPerMinute = 40.0f;
		constexpr float kSpeedOfSound = 343.0f;

		// How much of the sky the clouds cover at a point of the world (0 to 1): the weather of raster/volume/cloud_noise.comp
		float CloudCover(const CloudParams& clouds, const glm::vec2& drift, const glm::vec2& at);
		// The strike number `slot` of a storm, the copy of it that is nearest to `eye`. None where there is no cloud
		std::optional<LightningStrike> Plan(const CloudParams& clouds, const glm::vec2& drift, uint64_t slot, const glm::vec3& eye);
	}

	class WorldLightning {
	public:
		struct State {
			double Phase = 0.0;                       // strikes since the storm began, with decimals
			std::deque<LightningStrike> Called;       // by scripts, blueprints and the editor
			std::optional<LightningStrike> Next;      // of the storm: the one of this Slot
			uint64_t Slot = UINT64_MAX, CalledIDs = 0;
			glm::vec3 Eye{ 0.0f }, Ahead{ 0.0f, 0.0f, -1.0f };   // where the storm is seen from, and which way
		};
		static State& Get() { static State state; return state; }
		static void Reset() { Get() = State{}; }

		// The storm of WorldClouds goes on; the called ones too
		static void Advance(float seconds);
		static void AdvanceCalled(float seconds);
		// One now, that ends at `foot` (the clouds over it, wherever they are)
		static void Strike(const glm::vec3& foot, float power = 1.0f);
		// The one that shines, or the next one. Null: none in sight
		static const LightningStrike* Now();
	};

}
