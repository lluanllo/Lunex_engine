#pragma once

/**
 * @file ColorGrade.h
 * @brief The colour of the image, as a colourist sets it: white balance, contrast, saturation, and a tint and a level for
 * its shadows, its middle tones and its highlights. Worked out here once per frame for assets/shaders/shared/color_grade.glsl,
 * which every backend applies to the linear image, before the tone mapping.
 */

#include <glm/glm.hpp>

namespace Lunex {

	struct PostProcessConfig;

	struct ColorGrade {
		// As the shaders read it
		glm::vec4 White{ 1.0f };        // xyz: gain of each cone response, w: saturation
		glm::vec4 Shadows{ 1.0f };      // rgb: gain, w: contrast
		glm::vec4 Mids{ 1.0f };         // rgb: gain, w: 1 = there is something to do
		glm::vec4 Highlights{ 1.0f };   // rgb: gain

		static ColorGrade Of(const PostProcessConfig& config);

		// What makes a light of that temperature (kelvin) white, as a gain of each cone response. 6500: nothing.
		// `tint`: -1 greener, 1 more magenta
		static glm::vec3 WhiteBalance(float kelvin, float tint);
	};

}
