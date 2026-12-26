// The day and the night: where the sun and the moon are, when they rise, and the light the air leaves
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Sky/DaySky.h"

#include <cmath>
#include <cstdio>

namespace Suite_DaySky {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	bool Near(float a, float b, float slack) { return std::abs(a - b) <= slack; }

	int Run() {
		DaySkySettings s;
		s.Latitude = 40.0f;
		s.DayOfYear = 81.0f;   // equinox
		DaySkyState noon = DaySky::At(s, 12.0f);
		Check(Near(glm::degrees(std::asin(noon.Sun.y)), 50.0f, 0.3f), "at an equinox the sun climbs to 90 degrees less the latitude");
		Check(noon.Sun.z > 0.6f && Near(noon.Sun.x, 0.0f, 1e-3f), "in the north the sun of noon is in the south (+Z)");
		Check(DaySky::At(s, 7.0f).Sun.x > 0.5f && DaySky::At(s, 17.0f).Sun.x < -0.5f, "it rises in the east (+X) and sets in the west");
		Check(DaySky::At(s, 0.0f).Sun.y < -0.5f, "at midnight it is under the ground");
		float rise = 0.0f, set = 0.0f;
		bool up = false;
		Check(DaySky::SunriseSunset(s, rise, set, up) && Near(rise, 6.0f, 0.05f) && Near(set, 18.0f, 0.05f), "an equinox has twelve hours of day");
		s.DayOfYear = 172.0f;
		Check(DaySky::SunriseSunset(s, rise, set, up) && Near(set - rise, 14.85f, 0.1f), "a summer day at 40 degrees lasts almost 15 hours");
		Check(Near(DaySky::At(s, rise).Sun.y, 0.0f, 1e-3f) && Near(DaySky::At(s, set).Sun.y, 0.0f, 1e-3f), "the sun is on the horizon at sunrise and sunset");
		s.Latitude = 80.0f;
		Check(!DaySky::SunriseSunset(s, rise, set, up) && up, "near the pole the summer sun does not set");
		s.DayOfYear = 355.0f;
		Check(!DaySky::SunriseSunset(s, rise, set, up) && !up, "and the winter one does not rise");

		s = DaySkySettings{};
		noon = DaySky::At(s, 12.0f);
		const DaySkyState night = DaySky::At(s, 0.0f);
		Check(glm::dot(noon.Sun, noon.Moon) < -0.99f, "a full moon is opposite the sun");
		Check(night.ByMoon && night.LightIntensity > 0.02f && night.LightFrom == night.Moon, "it lights the night");
		s.MoonPhase = 0.0f;
		Check(DaySky::At(s, 0.0f).LightIntensity < 1e-3f, "a new moon does not");
		s = DaySkySettings{};
		Check(!noon.ByMoon && Near(noon.LightIntensity, s.SunIntensity * 0.9f, s.SunIntensity * 0.1f), "the air takes little of a high sun");

		DaySky::SunriseSunset(s, rise, set, up);
		const DaySkyState dusk = DaySky::At(s, set - 0.2f);
		Check(dusk.LightColor.r > dusk.LightColor.b * 3.0f && noon.LightColor.b > 0.6f, "the light of the sunset is red, the one of noon white");
		float last = noon.LightIntensity;
		bool falls = true, smooth = true;
		for (float h = 12.0f; h < 24.0f; h += 0.01f) {
			const DaySkyState now = DaySky::At(s, h);
			if (!now.ByMoon && now.LightIntensity > last + 1e-4f) falls = false;
			if (std::abs(now.LightIntensity - last) > 0.15f) { smooth = false; printf("at %.2f: %.3f after %.3f\n", h, now.LightIntensity, last); }
			last = now.LightIntensity;
		}
		Check(falls, "the light of the sun only fades from noon to the night");
		Check(smooth, "it never jumps, not even when the moon takes over");

		const glm::mat3 turn = DaySky::At(s, 3.0f).Stars;
		Check(Near(glm::determinant(turn), 1.0f, 1e-4f) && Near(glm::length(turn * glm::vec3(0.3f, 0.5f, 0.8f)), glm::length(glm::vec3(0.3f, 0.5f, 0.8f)), 1e-4f),
			"the stars turn without being bent or mirrored");
		const DaySkyState am = DaySky::At(s, 9.0f), pm = DaySky::At(s, 15.0f);
		Check(glm::length(am.Stars * am.Sun - pm.Stars * pm.Sun) < 1e-3f, "they turn the way the sun does");
		const float lat = glm::radians(s.Latitude);
		const glm::vec3 pole(0.0f, std::sin(lat), -std::cos(lat));
		Check(glm::length(turn * pole - DaySky::At(s, 9.0f).Stars * pole) < 1e-4f, "the star of the pole stays where it is");

		const glm::vec3 sun = glm::normalize(glm::vec3(0.4f, 0.3f, -0.2f));
		const DaySkyState placed = DaySky::WithSun(s, sun);
		Check(glm::length(placed.Sun - sun) < 1e-5f && glm::dot(placed.Moon, sun) < -0.99f, "a light of the scene can place the sun, and the moon with it");
		Check(DaySky::WrapHour(-1.0f) == 23.0f && DaySky::WrapHour(25.5f) == 1.5f, "hours go round");
		Check(DaySky::Darkness(glm::vec3(0, 1, 0)) == 0.0f && DaySky::Darkness(glm::vec3(0, -1, 0)) == 1.0f, "stars are for the night");
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Suite("DaySky", Run);

}
