#pragma once

/**
 * @file HairPresets.h
 * @brief Hairstyles to start from, made for the head they are put on: its front is +Z. Plain CPU work, any thread.
 */

#include "HairFit.h"

#include <vector>

namespace Lunex::Nature {

	struct HairPreset {
		const char* Name;
		const char* Group;                     // "Loose", "Tied", "Locks", "Short"
		const char* Help;
	};
	const std::vector<HairPreset>& HairPresets();

	struct HairDo { HairStyle Style; HairPhysics Physics; };
	HairDo MakeHairDo(const char* preset, const HairSkin& skin);

	// Hair that falls around a head from each guide: it starts along `flow` and hangs, out of the ball of the head.
	// `length`: meters. Gravity 0: it goes on as it starts
	void Drape(HairGuide& guide, const HairHead& head, const glm::vec3& flow, float length, float meter, float gravity);

	// A tie at `point`, its tail hanging `length` meters from there, out of the head
	HairTie MakeTie(const HairHead& head, float meter, const glm::vec3& point, const glm::vec3& out, float length, Weave is);

}
