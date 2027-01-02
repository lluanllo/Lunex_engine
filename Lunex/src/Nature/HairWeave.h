#pragma once

/**
 * @file HairWeave.h
 * @brief How many hairs go together along a curve: loose, as a braid, a rope or a dreadlock. Used by what is tied (HairTie) and by
 * the locks of a style. Plain CPU work, any thread.
 */

#include "HairGuides.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex::Nature {

	// A curve with a frame that goes along it without twisting
	struct Rail {
		struct Point { glm::vec3 At{ 0.0f }, Along{ 0, 1, 0 }, Side{ 1, 0, 0 }, Up{ 0, 0, 1 }; float Distance = 0.0f; };
		std::vector<Point> Points;
		explicit Rail(const std::vector<glm::vec3>& line, const glm::vec3& side = glm::vec3(0.0f));
		Rail() = default;
		float Length() const { return Points.empty() ? 0.0f : Points.back().Distance; }
		Point At(float distance) const;
	};

	// The tail of something tied, from where it is tied to its tip. That of a bun is its coil
	Rail TailOf(const HairTie& tie);

	struct Woven {
		Weave Is = Weave::Loose;
		float Width = 0.02f;                   // its radius where it is widest
		float Belly = 0.3f;                    // where that is, 0..1
		float Tip = 0.35f;                     // times Width, at the end
		float Turns = 6.0f;                    // crossings of a braid, turns of a rope
		float Fuzz = 0.1f;
		float Neck = 0.6f;                     // times Width, where it is tied
	};
	// Where a hair is, `t` of the way along it, from the middle of the curve: x along its Side and y along its Up
	glm::vec2 WovenAt(const Woven& of, uint64_t hair, float t);
	// The steps a hair needs to follow it
	int StepsOf(const Woven& of);

}
