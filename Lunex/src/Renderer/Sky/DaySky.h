#pragma once

/**
 * @file DaySky.h
 * @brief The day and the night of the world: where the sun, the moon and the stars are at an hour of a day of the
 * year at a latitude, and the light that reaches the ground through the air. No engine state: World asks it.
 *
 * World axes: +Y up, -Z north, +X east (before the north offset). The air is the one of
 * shaders/material_graph/atmosphere.glsl.
 */

#include <glm/glm.hpp>

namespace Lunex {

	struct DaySkySettings {
		float DayOfYear = 172.0f, Latitude = 40.0f, North = 0.0f;   // North: degrees the compass is turned
		float SunIntensity = 4.0f, SunSize = 0.545f;                // size: degrees across
		glm::vec3 Air{ 1.0f };                                      // air, dust, ozone (1 = the Earth's)
		glm::vec3 Ground{ 0.3f };
		float MoonPhase = 0.5f, MoonLight = 0.15f, MoonSize = 1.0f; // phase: 0 new, 0.5 full
		float Stars = 1.0f, StarAmount = 0.5f, MilkyWay = 1.0f, NightLight = 1.0f;
	};

	// The sky at one moment
	struct DaySkyState {
		glm::vec3 Sun{ 0.0f, 1.0f, 0.0f }, Moon{ 0.0f, -1.0f, 0.0f };   // toward them
		glm::mat3 Stars{ 1.0f };                                         // world -> the sphere of the stars
		// What lights the scene: the sun, or the moon once it is down
		glm::vec3 LightFrom{ 0.0f, 1.0f, 0.0f }, LightColor{ 1.0f };
		float LightIntensity = 0.0f;
		bool ByMoon = false;
	};

	namespace DaySky {
		float WrapHour(float hour);
		// Sun, moon and stars at an hour (solar time: the sun is highest at 12)
		DaySkyState At(const DaySkySettings& settings, float hour);
		// The same with the sun where a light of the scene puts it (toward the sun)
		DaySkyState WithSun(const DaySkySettings& settings, const glm::vec3& sun);
		// Hours the sun crosses the horizon; false when it does not that day (`up`: it stays up)
		bool SunriseSunset(const DaySkySettings& settings, float& sunrise, float& sunset, bool& up);
		// Light left after the air, looking from the ground toward `direction`
		glm::vec3 Transmittance(const glm::vec3& direction, const glm::vec3& air);
		// 0 in the light of the day, 1 at night: how much the stars are seen
		float Darkness(const glm::vec3& sun);
		// About the average color of the sky (backgrounds that cannot draw it)
		glm::vec3 Average(const DaySkySettings& settings, const DaySkyState& state);
	}

}
