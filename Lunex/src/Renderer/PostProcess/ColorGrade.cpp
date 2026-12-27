#include "stpch.h"
#include "ColorGrade.h"

#include "PostProcessRenderer.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kDaylight = 6500.0f;

		// A black body, in CIE 1960 (Krystek's fit, 1000 to 15000 K)
		glm::vec2 BlackBody(float t) {
			return { (0.860117757f + 1.54118254e-4f * t + 1.28641212e-7f * t * t) / (1.0f + 8.42420235e-4f * t + 7.08145163e-7f * t * t),
				(0.317398726f + 4.22806245e-5f * t + 4.20481691e-8f * t * t) / (1.0f - 2.89741816e-5f * t + 1.61456053e-7f * t * t) };
		}

		// Cone responses (CAT02) of a white of that chromaticity
		glm::vec3 Cones(const glm::vec2& uv) {
			const float d = 2.0f * uv.x - 8.0f * uv.y + 4.0f;
			const float x = 3.0f * uv.x / d, y = 2.0f * uv.y / d;
			const glm::vec3 xyz(x / y, 1.0f, (1.0f - x - y) / y);
			return { glm::dot(xyz, glm::vec3(0.7328f, 0.4296f, -0.1624f)), glm::dot(xyz, glm::vec3(-0.7036f, 1.6975f, 0.0061f)), glm::dot(xyz, glm::vec3(0.0030f, 0.0136f, 0.9834f)) };
		}

		// A tint moves the colour, not how bright it is: that is its level
		glm::vec3 Gain(const glm::vec3& color, float level) {
			const float mean = (color.r + color.g + color.b) / 3.0f;
			return (mean > 1e-4f ? color / mean : glm::vec3(1.0f)) * std::max(level, 0.0f);
		}
	}

	glm::vec3 ColorGrade::WhiteBalance(float kelvin, float tint) {
		glm::vec2 light = BlackBody(std::clamp(kelvin, 1000.0f, 15000.0f));
		light.y += 0.02f * std::clamp(tint, -1.0f, 1.0f);   // (a greener light: the image makes up for it with magenta)
		return Cones(BlackBody(kDaylight)) / glm::max(Cones(light), glm::vec3(1e-3f));
	}

	ColorGrade ColorGrade::Of(const PostProcessConfig& c) {
		ColorGrade g;
		g.White = glm::vec4(WhiteBalance(c.WhiteTemperature, c.WhiteTint), std::max(c.Saturation, 0.0f));
		g.Shadows = glm::vec4(Gain(c.ShadowColor, c.ShadowLevel), std::max(c.Contrast, 0.0f));
		g.Mids = glm::vec4(Gain(c.MidColor, c.MidLevel), 0.0f);
		g.Highlights = glm::vec4(Gain(c.HighlightColor, c.HighlightLevel), 0.0f);
		const auto one = [](const glm::vec3& v) { return glm::all(glm::lessThan(glm::abs(v - 1.0f), glm::vec3(1e-4f))); };
		const bool idle = one(glm::vec3(g.White)) && one(glm::vec3(g.Shadows)) && one(glm::vec3(g.Mids)) && one(glm::vec3(g.Highlights)) && g.White.w == 1.0f && g.Shadows.w == 1.0f;
		g.Mids.w = idle ? 0.0f : 1.0f;
		return g;
	}

}
