#include "stpch.h"
#include "DaySky.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::DaySky {

	namespace {
		constexpr float kPi = 3.14159265359f;
		constexpr float kGround = 6360.0f, kTop = 6460.0f, kEye = 0.2f;   // km, as in atmosphere.glsl

		glm::vec3 Extinction(float height, const glm::vec3& air) {
			height = std::max(height, 0.0f);
			return glm::vec3(5.802f, 13.558f, 33.1f) * 1e-3f * std::exp(-height / 8.0f) * air.x
				+ glm::vec3(4.44e-3f) * std::exp(-height / 1.2f) * air.y
				+ glm::vec3(0.650f, 1.881f, 0.085f) * 1e-3f * std::max(1.0f - std::abs(height - 25.0f) / 15.0f, 0.0f) * air.z;
		}

		float Declination(float dayOfYear) { return glm::radians(23.44f) * std::sin(2.0f * kPi * (284.0f + dayOfYear) / 365.0f); }

		glm::vec3 Turn(const glm::vec3& v, float degrees) {
			const float a = glm::radians(degrees), c = std::cos(a), s = std::sin(a);
			return { c * v.x - s * v.z, v.y, s * v.x + c * v.z };
		}

		// Toward a body at an hour angle (0 = highest, growing to the west)
		glm::vec3 Toward(float hourAngle, float declination, float latitude) {
			const float up = std::sin(latitude) * std::sin(declination) + std::cos(latitude) * std::cos(declination) * std::cos(hourAngle);
			const float north = std::cos(latitude) * std::sin(declination) - std::sin(latitude) * std::cos(declination) * std::cos(hourAngle);
			return glm::normalize(glm::vec3(-std::cos(declination) * std::sin(hourAngle), up, -north));
		}

		void Light(const DaySkySettings& s, DaySkyState& state) {
			// (half of the sun is still up when its center is on the horizon)
			const glm::vec3 sun = Transmittance(state.Sun, s.Air) * s.SunIntensity * glm::smoothstep(-0.015f, 0.01f, state.Sun.y);
			const float lit = 0.5f * (1.0f - glm::dot(state.Sun, state.Moon));   // part of the moon in the light
			const glm::vec3 moon = Transmittance(state.Moon, s.Air) * glm::vec3(0.62f, 0.76f, 1.0f) * s.MoonLight * lit *
				glm::smoothstep(-0.01f, 0.06f, state.Moon.y) * glm::smoothstep(-0.015f, -0.1f, state.Sun.y);
			state.ByMoon = state.Sun.y < -0.015f;
			const glm::vec3 light = state.ByMoon ? moon : sun;
			state.LightFrom = state.ByMoon ? state.Moon : state.Sun;
			state.LightIntensity = std::max({ light.r, light.g, light.b });
			state.LightColor = state.LightIntensity > 1e-6f ? light / state.LightIntensity : glm::vec3(1.0f);
		}
	}

	float WrapHour(float hour) {
		hour = std::fmod(hour, 24.0f);
		return hour < 0.0f ? hour + 24.0f : hour;
	}

	DaySkyState At(const DaySkySettings& s, float hour) {
		DaySkyState state;
		const float angle = (WrapHour(hour) - 12.0f) / 12.0f * kPi, latitude = glm::radians(std::clamp(s.Latitude, -90.0f, 90.0f));
		const float declination = Declination(s.DayOfYear);
		state.Sun = Turn(Toward(angle, declination, latitude), s.North);
		// The moon falls behind the sun as its phase grows: the full one is opposite, high in winter
		state.Moon = Turn(Toward(angle - s.MoonPhase * 2.0f * kPi, declination * std::cos(s.MoonPhase * 2.0f * kPi), latitude), s.North);
		// The stars turn around the pole, and a whole turn more every year
		const glm::vec3 pole = Turn(glm::vec3(0.0f, std::sin(latitude), -std::cos(latitude)), s.North);
		const float turned = angle + s.DayOfYear / 365.0f * 2.0f * kPi;
		const glm::vec3 side = glm::normalize(glm::cross(pole, std::abs(pole.y) < 0.99f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
		const glm::vec3 other = glm::cross(pole, side);
		const float c = std::cos(turned), k = std::sin(turned);
		state.Stars = glm::transpose(glm::mat3(other * c + side * k, pole, side * c - other * k));
		Light(s, state);
		return state;
	}

	DaySkyState WithSun(const DaySkySettings& s, const glm::vec3& sun) {
		DaySkyState state = At(s, 0.0f);
		state.Sun = glm::normalize(sun);
		const float turn = (1.0f - 2.0f * std::abs(glm::fract(s.MoonPhase) - 0.5f)) * kPi;   // 0 beside the sun, pi opposite
		const glm::vec3 level(state.Sun.z, 0.0f, -state.Sun.x);
		const glm::vec3 axis = glm::length(level) > 1e-3f ? glm::normalize(level) : glm::vec3(1.0f, 0.0f, 0.0f);
		state.Moon = glm::normalize(glm::vec3(glm::rotate(glm::mat4(1.0f), turn, axis) * glm::vec4(state.Sun, 0.0f)));
		Light(s, state);
		return state;
	}

	bool SunriseSunset(const DaySkySettings& s, float& sunrise, float& sunset, bool& up) {
		const float latitude = glm::radians(std::clamp(s.Latitude, -89.9f, 89.9f));
		const float c = -std::tan(latitude) * std::tan(Declination(s.DayOfYear));
		up = c <= -1.0f;
		if (c <= -1.0f || c >= 1.0f) return false;
		const float half = std::acos(c) / kPi * 12.0f;
		sunrise = 12.0f - half;
		sunset = 12.0f + half;
		return true;
	}

	glm::vec3 Transmittance(const glm::vec3& direction, const glm::vec3& air) {
		const glm::vec3 eye(0.0f, kGround + kEye, 0.0f), d = glm::normalize(direction);
		const float b = glm::dot(eye, d), end = -b + std::sqrt(std::max(b * b - glm::dot(eye, eye) + kTop * kTop, 0.0f));
		glm::vec3 depth(0.0f);
		constexpr int kSteps = 32;
		for (int i = 0; i < kSteps; i++) {
			const float t0 = static_cast<float>(i) / kSteps, t1 = static_cast<float>(i + 1) / kSteps;
			const float t = 0.5f * (t0 * t0 + t1 * t1) * end;
			depth += Extinction(glm::length(eye + d * t) - kGround, air) * (t1 * t1 - t0 * t0) * end;
		}
		return glm::exp(-depth);
	}

	float Darkness(const glm::vec3& sun) { return 1.0f - glm::smoothstep(-0.22f, -0.03f, sun.y); }

	glm::vec3 Average(const DaySkySettings& s, const DaySkyState& state) {
		const float day = glm::smoothstep(-0.12f, 0.4f, state.Sun.y);
		const glm::vec3 low(0.11f, 0.075f, 0.07f), high(0.055f, 0.09f, 0.16f);
		return s.SunIntensity * day * glm::mix(low, high, day) + glm::vec3(0.006f, 0.010f, 0.022f) * s.NightLight;
	}

}
