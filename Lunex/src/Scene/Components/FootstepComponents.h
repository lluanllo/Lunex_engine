#pragma once

/**
 * @file FootstepComponents.h
 * @brief The sound of the feet of who walks, by what it steps on
 */

#include "Gameplay/Footsteps.h"

#include <glm/glm.hpp>

#include <string>

namespace Lunex {

	// Each step plays `Sound` where the foot is. Its clips are sorted by surface (Switch group "Surface"), and
	// the surface is the one of the material under the foot (MaterialAsset::GetSurface)
	struct FootstepsComponent {
		std::string Sound;                     // .luaudio or an audio file
		float Volume = 1.0f;
		Footsteps::Source From = Footsteps::Source::Automatic;
		float StepLength = 0.75f;              // Distance: meters of a step when walking
		float LoudSpeed = 5.0f;                // m/s of the full volume
		bool Landing = true;                   // after a jump or a fall

		// Runtime (FootstepSystem)
		struct Walk {
			Footsteps::Foot Feet[2];
			Footsteps::Stride Stride;
			glm::vec3 Last{ 0.0f };
			float Speed = 0.0f, Since = 1.0f, Airborne = 0.0f, Rest = 0.0f, Leg = 0.0f;
			bool Known = false;
			bool Marked = false;               // its animations have step events
			int Bones[3] = { -1, -1, -1 };     // left foot, right foot and hips in the skeleton BonesOf
			const void* BonesOf = nullptr;
			std::string Surface;               // of the last step (shown in the inspector)
			int Steps = 0;
		} Run;

		FootstepsComponent() = default;
		FootstepsComponent(const FootstepsComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		FootstepsComponent(FootstepsComponent&&) = default;
		FootstepsComponent& operator=(FootstepsComponent&&) = default;
		FootstepsComponent& operator=(const FootstepsComponent& o) {
			Sound = o.Sound; Volume = o.Volume; From = o.From; StepLength = o.StepLength; LoudSpeed = o.LoudSpeed; Landing = o.Landing;
			Run = {};
			return *this;
		}
	};
	// (From is written apart)
#define LNX_FOOTSTEPS_FIELDS(F) F(Sound) F(Volume) F(StepLength) F(LoudSpeed) F(Landing)

}
