// Post process zones: how the settings of a place mix over those of the project, how far it reaches, and the colour grading
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/PostProcess/ColorGrade.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/PostProcess/PostProcessZones.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdio>
#include <set>

namespace Suite_PostProcessZone {

	using namespace Lunex;
	using PostProcessZones::Area;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}
	bool Near(float a, float b, float slack = 1e-3f) { return std::abs(a - b) <= slack; }
	glm::vec3 N(float v) { return glm::vec3(v); }

	int Run() {
		// ---- The table of settings
		std::set<std::string> names;
		bool strengths = true, there = true;
		for (const PostProcessField& f : PostProcessZones::Fields()) {
			names.insert(f.Name);
			if (f.Strength) strengths &= PostProcessZones::Find(f.Strength) != nullptr;
			PostProcessConfig c;
			const glm::vec3 value = f.Kind == PostProcessField::Type::Color ? glm::vec3(0.1f, 0.2f, 0.3f) : f.Kind == PostProcessField::Type::Switch ? N(f.Read(c).x > 0.5f ? 0.0f : 1.0f) : N(f.Max);
			f.Write(c, value);
			there &= glm::length(f.Read(c) - value) < 1e-4f;
		}
		Check(names.size() == PostProcessZones::Fields().size(), "no setting is twice");
		Check(strengths, "the strength of every effect is a setting");
		Check(there, "what is written is read back");
		Check(!PostProcessZones::Find("PathTracer"), "an unknown name is not found");

		// ---- Mixing
		PostProcessConfig base, c;
		base.EnableBloom = false; base.BloomIntensity = 0.5f; base.Saturation = 1.0f; base.Exposure = 1.0f;
		c = base;
		PostProcessZones::Mix(c, { { "Saturation", N(0.0f) } }, 0.25f);
		Check(Near(c.Saturation, 0.75f), "a number goes a quarter of the way");
		Check(c.BloomIntensity == base.BloomIntensity && c.Contrast == base.Contrast, "what it does not have stays");
		c = base;
		PostProcessZones::Mix(c, { { "Exposure", N(4.0f) } }, 0.5f);
		Check(Near(c.Exposure, 2.0f), "the exposure goes by stops");
		c = base;
		PostProcessZones::Mix(c, { { "Saturation", N(0.0f) } }, 0.0f);
		Check(c.Saturation == 1.0f, "without weight nothing changes");
		c = base;
		PostProcessZones::Mix(c, { { "NotASetting", N(3.0f) }, { "Saturation", N(0.5f) } }, 5.0f);
		Check(Near(c.Saturation, 0.5f), "an unknown one is skipped, and a weight over 1 is 1");

		c = base;
		PostProcessZones::Mix(c, { { "EnableBloom", N(1.0f) } }, 0.1f);
		Check(c.EnableBloom && Near(c.BloomIntensity, 0.05f), "an effect comes in from nothing");
		c = base;
		PostProcessZones::Mix(c, { { "BloomIntensity", N(2.0f) }, { "EnableBloom", N(1.0f) } }, 0.5f);
		Check(c.EnableBloom && Near(c.BloomIntensity, 1.0f), "towards the strength of the zone");
		base.EnableBloom = true;
		c = base;
		PostProcessZones::Mix(c, { { "EnableBloom", N(0.0f) } }, 0.75f);
		Check(c.EnableBloom && Near(c.BloomIntensity, 0.125f), "and goes away little by little");
		c = base;
		PostProcessZones::Mix(c, { { "EnableBloom", N(0.0f) } }, 1.0f);
		Check(!c.EnableBloom, "until it is off");

		// ---- Reach
		const glm::mat4 box = glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(10.0f, 0.0f, 0.0f)), glm::vec3(4.0f, 2.0f, 2.0f));
		Check(PostProcessZones::Reach(Area::Everywhere, box, 0.0f, N(500.0f)) == 1.0f, "everywhere is everywhere");
		Check(PostProcessZones::Reach(Area::Box, box, 1.0f, { 11.9f, 0.9f, 0.0f }) == 1.0f, "inside the box");
		Check(Near(PostProcessZones::Reach(Area::Box, box, 2.0f, { 13.0f, 0.0f, 0.0f }), 0.5f), "half way through its fade");
		Check(PostProcessZones::Reach(Area::Box, box, 1.0f, { 13.1f, 0.0f, 0.0f }) == 0.0f, "out of it");
		Check(PostProcessZones::Reach(Area::Box, box, 0.0f, { 12.1f, 0.0f, 0.0f }) == 0.0f, "without fade it ends at the edge");
		const glm::mat4 turned = glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(10.0f, 1.0f, 1.0f));
		Check(PostProcessZones::Reach(Area::Box, turned, 0.0f, { 0.0f, 0.0f, 4.5f }) == 1.0f && PostProcessZones::Reach(Area::Box, turned, 0.0f, { 4.5f, 0.0f, 0.0f }) == 0.0f, "it turns with the entity");
		const glm::mat4 ball = glm::scale(glm::mat4(1.0f), N(4.0f));
		Check(PostProcessZones::Reach(Area::Sphere, ball, 0.0f, { 1.5f, 1.5f, 0.0f }) == 0.0f && PostProcessZones::Reach(Area::Sphere, ball, 0.0f, { 1.3f, 1.3f, 0.0f }) == 1.0f, "a ball is round");
		Check(Near(PostProcessZones::Reach(Area::Sphere, ball, 2.0f, { 0.0f, 3.0f, 0.0f }), 0.5f), "and fades in metres");
		Check(PostProcessZones::Reach(Area::Box, glm::mat4(0.0f), 1.0f, N(0.0f)) == 0.0f, "one without size is nowhere");

		// ---- Colour grading
		PostProcessConfig plain;
		Check(ColorGrade::Of(plain).Mids.w == 0.0f, "nothing to do by default");
		const glm::vec3 neutral = ColorGrade::WhiteBalance(6500.0f, 0.0f), warm = ColorGrade::WhiteBalance(10000.0f, 0.0f), cold = ColorGrade::WhiteBalance(3000.0f, 0.0f);
		Check(Near(neutral.x, 1.0f, 1e-5f) && Near(neutral.y, 1.0f, 1e-5f) && Near(neutral.z, 1.0f, 1e-5f), "daylight is white");
		Check(warm.x > warm.z && cold.z > cold.x, "a higher temperature is warmer, a lower one colder");
		const glm::vec3 magenta = ColorGrade::WhiteBalance(6500.0f, 1.0f);
		Check(magenta.y < magenta.x && magenta.y < magenta.z, "a positive tint takes green away");
		plain.ShadowColor = { 0.5f, 0.5f, 0.5f };
		Check(ColorGrade::Of(plain).Mids.w == 0.0f, "a grey tint tints nothing: how bright it is has its own setting");
		plain.ShadowLevel = 1.5f;
		Check(ColorGrade::Of(plain).Mids.w == 1.0f && Near(ColorGrade::Of(plain).Shadows.x, 1.5f), "a level does");

		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Suite("PostProcessZone", Run);

}
