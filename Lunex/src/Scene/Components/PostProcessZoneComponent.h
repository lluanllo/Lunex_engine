#pragma once

/**
 * @file PostProcessZoneComponent.h
 * @brief Image settings of a place: a cave with its own exposure, a dream without colour, a hot desert. Of the settings
 * of the project it changes only those it has. The entity gives the place and the size (its scale).
 */

#include "Renderer/PostProcess/PostProcessZones.h"

#include <vector>

namespace Lunex {

	struct PostProcessZoneComponent {
		PostProcessZones::Area Area = PostProcessZones::Area::Box;
		bool Enabled = true;
		float FadeDistance = 2.0f;                  // metres out of its edge where it comes in little by little
		float Weight = 1.0f;                        // how much of it is taken
		int Priority = 0;                           // where several meet, the higher goes over the others
		std::vector<PostProcessOverride> Values;

		// A setting by its name; false when there is none
		bool Set(std::string_view name, const glm::vec3& value) {
			if (!PostProcessZones::Find(name)) return false;
			for (PostProcessOverride& v : Values) if (v.Name == name) { v.Value = value; return true; }
			Values.push_back({ std::string(name), value });
			return true;
		}
	};
#define LNX_POST_ZONE_FIELDS(F) F(Enabled) F(FadeDistance) F(Weight) F(Priority)

}
