// Wind, magnets, whirlwinds and thick air: what a field does at a point (Physics/Fields)
#include "../Suite.h"
#include "Physics/Fields/ForceField.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdio>

namespace Suite_ForceField {

	using namespace Lunex;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }
	static void Within(float value, float from, float to, const char* what) {
		if (value >= from && value <= to) g_Pass++; else { g_Fail++; printf("FAIL %s: %g is not in %g..%g\n", what, value, from, to); }
	}

	// As ForceFieldSystem::Gather makes them, blowing to -Z
	static ForceField Make(ForceField::Kind kind, ForceField::Area area, float strength, const glm::vec3& size = glm::vec3(4.0f), float falloff = 0.0f) {
		ForceField f;
		f.Data.ToArea = glm::inverse(glm::scale(glm::mat4(1.0f), size));
		f.Data.Axis = glm::vec4(kind == ForceField::Kind::Vortex ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, -1.0f), static_cast<float>(kind));
		f.Data.Middle = glm::vec4(glm::vec3(0.0f), static_cast<float>(area));
		f.Data.Power = glm::vec4(strength, 0.0f, 0.0f, falloff);
		f.Data.Gust = glm::vec4(0.0f, 0.25f, 0.0f, 0.0f);
		if (area != ForceField::Area::Everywhere) { f.Min = size * -0.5f; f.Max = size * 0.5f; }
		return f;
	}

	static void Areas() {
		using K = ForceField::Kind; using A = ForceField::Area;
		const auto wind = [](A area, const glm::vec3& p, float falloff = 0.0f) { return glm::length(ForceFields::Of(Make(K::Wind, area, 10.0f, glm::vec3(4.0f), falloff), p).Air); };
		Within(wind(A::Everywhere, { 900.0f, 5.0f, 3.0f }), 9.99f, 10.01f, "everywhere is everywhere");
		Within(wind(A::Box, { 1.9f, 1.9f, 1.9f }), 9.99f, 10.01f, "the corner of a box");
		Check(wind(A::Box, { 2.1f, 0.0f, 0.0f }) == 0.0f, "out of a box");
		Check(wind(A::Sphere, { 1.9f, 1.9f, 1.9f }) == 0.0f, "a sphere has no corners");
		Within(wind(A::Sphere, { 0.0f, 1.0f, 0.0f }, 1.0f), 4.99f, 5.01f, "half way out, with all the falloff");
		Check(wind(A::Cone, { 1.5f, 0.0f, 1.9f }) == 0.0f && wind(A::Cone, { 1.5f, 0.0f, -1.9f }) > 0.0f, "a cone opens to where it blows");
		Check(wind(A::Cone, { 0.0f, 0.0f, 2.1f }) == 0.0f && wind(A::Cone, { 0.0f, 0.0f, -2.1f }) == 0.0f, "and has two ends");
	}

	static void Kinds() {
		using K = ForceField::Kind; using A = ForceField::Area;
		Check(ForceFields::Of(Make(K::Wind, A::Box, 10.0f), glm::vec3(0.0f)).Air.z < -9.9f, "wind goes forwards");
		Check(ForceFields::Of(Make(K::Attract, A::Sphere, 10.0f), { 1.0f, 0.0f, 0.0f }).Push.x < -9.9f, "a magnet pulls");
		Check(ForceFields::Of(Make(K::Attract, A::Sphere, -10.0f), { 1.0f, 0.0f, 0.0f }).Push.x > 9.9f, "and pushes when it is negative");
		Check(ForceFields::Of(Make(K::Attract, A::Sphere, 10.0f), glm::vec3(0.0f)).Push == glm::vec3(0.0f), "at its very middle it is still");
		ForceField vortex = Make(K::Vortex, A::Box, 10.0f, glm::vec3(8.0f));
		vortex.Data.Power.y = 3.0f; vortex.Data.Power.z = 5.0f;
		const FieldEffect v = ForceFields::Of(vortex, { 2.0f, 0.0f, 0.0f });
		Within(std::abs(v.Air.z), 9.9f, 10.1f, "a whirlwind turns");
		Within(v.Air.x, -3.1f, -2.9f, "goes in");
		Within(v.Air.y, 4.9f, 5.1f, "and rises");
		const FieldEffect at = ForceFields::Of(vortex, glm::vec3(0.0f));
		Check(std::isfinite(at.Air.x) && at.Air.y > 4.9f, "its axis has no direction to turn to");
		Within(ForceFields::Of(Make(K::Thick, A::Box, 3.0f), glm::vec3(0.0f)).Thick, 2.99f, 3.01f, "thick air");

		// Gusts keep the mean, and do not turn the wind round
		ForceField gusty = Make(K::Wind, A::Everywhere, 10.0f);
		gusty.Data.Gust.x = 0.5f;
		float sum = 0.0f, least = 1e9f, most = 0.0f;
		for (int i = 0; i < 4000; i++) {
			gusty.Data.Gust.z = static_cast<float>(i) * 0.05f;
			const float s = -ForceFields::Of(gusty, { 1.0f, 2.0f, 3.0f }).Air.z;
			sum += s; least = std::min(least, s); most = std::max(most, s);
		}
		Within(sum / 4000.0f, 9.5f, 10.5f, "the mean of the gusts");
		Check(least >= 5.0f && most <= 15.0f && most - least > 5.0f, "their range");

		// Eddies: no way is the one they go to, and nothing gathers
		const ForceField eddies = Make(K::Turbulence, A::Everywhere, 5.0f);
		glm::vec3 mean(0.0f);
		float spread = 0.0f, speed = 0.0f;
		int n = 0;
		for (int x = 0; x < 16; x++) for (int y = 0; y < 16; y++) for (int z = 0; z < 16; z++, n++) {
			const glm::vec3 p = glm::vec3(x, y, z) * 1.7f;
			const glm::vec3 a = ForceFields::Of(eddies, p).Air;
			mean += a; speed += glm::length(a);
			float d = 0.0f;
			for (int k = 0; k < 3; k++) { glm::vec3 h(0.0f); h[k] = 0.01f; d += (ForceFields::Of(eddies, p + h).Air[k] - ForceFields::Of(eddies, p - h).Air[k]) / 0.02f; }
			spread = std::max(spread, std::abs(d));
		}
		Within(glm::length(mean) / static_cast<float>(n), 0.0f, 0.6f, "the mean of the eddies");
		Within(speed / static_cast<float>(n), 2.5f, 7.5f, "their speed");
		Within(spread, 0.0f, 0.05f, "they neither gather nor spread");
	}

	static void Moving() {
		FieldEffect air;
		air.Air = { 10.0f, 0.0f, 0.0f };
		air.Blow = 1.0f;
		glm::vec3 slow(0.0f), fast(0.0f);
		for (int i = 0; i < 30; i++) slow = air.Move(slow, ForceField::kFollow, 1.0f / 30.0f);
		for (int i = 0; i < 240; i++) fast = air.Move(fast, ForceField::kFollow, 1.0f / 240.0f);
		Check(glm::distance(slow, fast) < 0.01f, "the same at 30 and at 240 steps a second");
		Within(slow.x, 9.0f, 10.0f, "light things take the speed of the wind");
		FieldEffect thick;
		thick.Thick = 3.0f;
		Within(thick.Move({ 1.0f, 0.0f, 0.0f }, 2.5f, 1000.0f).x, 0.0f, 1e-3f, "a long step does not turn it back");

		// 0.5 * 1.2 * 1.1 * 10^2 = 66 N on a square metre
		const glm::vec3 push = AirOnFace(air, glm::vec3(0.0f), { -1.0f, 0.0f, 0.0f }, 1.0f, 1.0f);
		Within(push.x, 65.0f, 67.0f, "a wind of 10 m/s on a square metre");
		Check(AirOnFace(air, glm::vec3(0.0f), { 1.0f, 0.0f, 0.0f }, 1.0f, 1.0f) == glm::vec3(0.0f), "nothing on the face behind");
		Check(AirOnFace(air, { 10.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, 1.0f, 1.0f) == glm::vec3(0.0f), "nor on what goes with it");
	}

	static void Choosing() {
		ForceFields all;
		all.Items.push_back(Make(ForceField::Kind::Wind, ForceField::Area::Box, 10.0f));
		all.Items.push_back(Make(ForceField::Kind::Wind, ForceField::Area::Everywhere, 2.0f));
		all.Items[0].Acts = ForceField::Cloth;
		Check(all.Near(ForceField::Cloth, glm::vec3(-1.0f), glm::vec3(1.0f)).Items.size() == 2, "both reach the cloth");
		Check(all.Near(ForceField::Bodies, glm::vec3(-1.0f), glm::vec3(1.0f)).Items.size() == 1, "one is only for cloth");
		Check(all.Near(ForceField::Cloth, glm::vec3(5.0f), glm::vec3(6.0f)).Items.size() == 1, "and does not get this far");
		Within(glm::length(all.At(glm::vec3(0.0f)).Air), 11.9f, 12.1f, "winds add up");
		float distance;
		const glm::vec3 from = all.Items[0].From({ 0.0f, 0.0f, -1.0f }, distance);
		Check(from.z > 0.99f, "the wind comes from behind it");
		Within(distance, 2.99f, 3.01f, "from the side of the box that it comes in by");
	}

	static int Run() {
		g_Pass = g_Fail = 0;
		Areas(); Kinds(); Moving(); Choosing();
		printf("ForceField: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}
	static LunexTests::Registrar s_Registrar("ForceField", Run);

}
