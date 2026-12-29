// LightLists: every light that reaches a point is in the list of its cell (the path tracer looks at no other)
#include "../Suite.h"
#include "Renderer/Vulkan/PathTracer/Lights/LightLists.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>

namespace Suite_LightLists {

using namespace Lunex;
using namespace Lunex::PathTrace;
static int pass = 0, fail = 0;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static std::mt19937 rng(7);
static float U(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }

static ListedLight Sun() { ListedLight l; l.Reach = LightReach::All(); l.Power = 3.0f; return l; }
static ListedLight Lamp(const glm::vec3& p, float range, float power) { ListedLight l; l.Reach = LightReach::Sphere(p, range); l.Power = power; return l; }
static ListedLight Spot(const glm::vec3& p, float range, float power, const glm::vec3& d, float degrees) {
	ListedLight l = Lamp(p, range, power);
	l.Direction = glm::normalize(d);
	l.CosCone = std::cos(glm::radians(degrees));
	return l;
}
static std::vector<ListedLight> Town(int lamps, const glm::vec3& half) {
	std::vector<ListedLight> lights;
	for (int i = 0; i < lamps; i++) {
		if (i == lamps / 2) lights.push_back(Sun());
		const glm::vec3 p(U(-half.x, half.x), U(-half.y, half.y), U(-half.z, half.z));
		if (i % 4 == 0) lights.push_back(Spot(p, U(4, 20), U(0.5f, 9), { U(-1, 1), U(-1, 1), U(-1, 1) }, U(5, 100)));
		else lights.push_back(Lamp(p, U(2, 12), U(0.5f, 9)));
	}
	return lights;
}

// The same limits as punctualLight (lib/lights.glsl)
static bool Reaches(const ListedLight& l, const glm::vec3& p) {
	if (l.Reach.Type == LightReach::Kind::Everywhere) return true;
	if (l.Reach.Type == LightReach::Kind::Nothing) return false;
	const glm::vec3 v = p - l.Reach.Center;
	const float d = glm::length(v);
	return d < l.Reach.Radius && glm::dot(v / std::max(d, 1e-4f), l.Direction) > l.CosCone;
}

// Lights that move and flicker: the lists they were given stay good for a while, and miss none of them meanwhile
static void VerifyMoving() {
	std::vector<ListedLight> lights = Town(120, { 40, 4, 40 });
	LightLists lists;
	lists.Update(lights);
	std::vector<glm::vec3> speeds;
	for (size_t i = 0; i < lights.size(); i++) speeds.push_back(i % 5 == 0 ? glm::vec3(U(-0.05f, 0.05f), 0.0f, U(-0.05f, 0.05f)) : glm::vec3(0.0f));
	int made = 0, missing = 0;
	for (int frame = 0; frame < 60; frame++) {
		for (size_t i = 0; i < lights.size(); i++) {
			lights[i].Reach.Center += speeds[i];
			lights[i].Power = std::max(lights[i].Power * U(0.95f, 1.05f), 0.01f);
			if (i % 5 == 0) lights[i].Direction = glm::normalize(lights[i].Direction + glm::vec3(0.02f, 0.0f, 0.01f));
		}
		made += lists.Update(lights);
		const std::vector<uint32_t>& data = lists.GetData();
		for (int k = 0; k < 400; k++) {
			const glm::vec3 p(U(-60, 60), U(-10, 10), U(-60, 60));
			const uint32_t entry = lists.Find(p), first = LightLists::FirstOf(entry), count = LightLists::CountOf(entry);
			for (uint32_t l = 0; l < lights.size(); l++)
				if (Reaches(lights[l], p) && std::find(data.begin() + first, data.begin() + first + count, l) == data.begin() + first + count) missing++;
		}
	}
	CHECK(missing == 0, "moving: %d lights missing", missing);
	CHECK(made > 0 && made < 25, "moving: made %d times in 60 frames", made);
	printf("  moving       made %d times in 60 frames\n", made);
}

static void Verify(const char* name, const std::vector<ListedLight>& lights, const glm::vec3& half) {
	LightLists lists;
	CHECK(lists.Update(lights), "%s: made", name);
	CHECK(!lists.Update(lights), "%s: not again for the same lights", name);
	const std::vector<uint32_t>& data = lists.GetData();
	int missing = 0, sunLate = 0, longLists = 0, most = 0;
	double listed = 0.0, reach = 0.0;
	const int points = 20000;
	for (int i = 0; i < points; i++) {
		const glm::vec3 p(U(-half.x, half.x), U(-half.y, half.y), U(-half.z, half.z));
		const uint32_t entry = lists.Find(p), first = LightLists::FirstOf(entry), count = LightLists::CountOf(entry);
		bool local = false;
		for (uint32_t k = 0; k < count; k++) {
			const bool everywhere = lights[data[first + k]].Reach.Type == LightReach::Kind::Everywhere;
			if (everywhere && local) sunLate++;
			local |= !everywhere;
		}
		for (uint32_t l = 0; l < lights.size(); l++) {
			if (!Reaches(lights[l], p)) continue;
			reach++;
			if (std::find(data.begin() + first, data.begin() + first + count, l) == data.begin() + first + count) missing++;
		}
		listed += count;
		most = std::max(most, static_cast<int>(count));
		longLists += count > kLightsLooked;
	}
	CHECK(missing == 0, "%s: %d lights missing", name, missing);
	CHECK(sunLate == 0, "%s: %d directional lights after local ones", name, sunLate);
	std::vector<ListedLight> moved = lights;
	double ms = 1e9;
	for (int i = 0; i < 9; i++) {
		for (ListedLight& l : moved) l.Reach.Center.x += 2.5f;
		const auto start = std::chrono::steady_clock::now();
		CHECK(lists.Update(moved), "%s: made again when they move", name);
		ms = std::min(ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	}
	printf("  %-12s %4zu lights: %.1f reach a point, %.1f in its list (most %d, %.1f%% over %u), %zu KB, %.3f ms\n",
		name, lights.size(), reach / points, listed / points, most, 100.0 * longLists / points, kLightsLooked, data.size() / 256, ms);
}

int RunSuite() {
	{
		LightLists lists;
		CHECK(!lists.Update(Town(15, glm::vec3(30.0f))) && lists.GetData().size() == 8, "few lights: no lists");
		CHECK(lists.Update(Town(16, glm::vec3(30.0f))), "17 lights: lists");
		CHECK(lists.Update({}) && lists.GetData().size() == 8, "and none again");
	}
	VerifyMoving();
	Verify("street", Town(120, { 40, 4, 40 }), { 60, 10, 60 });
	Verify("city", Town(1000, { 400, 10, 400 }), { 420, 30, 420 });
	Verify("crowded", Town(1000, { 25, 5, 25 }), { 40, 20, 40 });
	{
		std::vector<ListedLight> lights = Town(60, { 20, 4, 20 });
		lights.push_back(Lamp({ 5, 5, 5 }, 1e6f, 1e6f));   // one that reaches everything
		Verify("huge range", lights, { 60, 10, 60 });
	}
	{
		std::vector<ListedLight> lights;
		for (int i = 0; i < 40; i++) lights.push_back(Lamp({ 1, 2, 3 }, 5.0f, 1.0f));   // nothing to tell apart
		Verify("one place", lights, { 8, 8, 8 });
	}
	{
		// Only suns, and lights that are off
		std::vector<ListedLight> lights(20, Sun());
		lights.resize(30);
		LightLists lists;
		lists.Update(lights);
		CHECK(LightLists::CountOf(lists.Find({ 0, 0, 0 })) == 20 && LightLists::CountOf(lists.Find({ 1e5f, 0, 0 })) == 20, "suns everywhere");
	}
	{
		// A list that is looked at in part: the strongest there go first
		std::vector<ListedLight> lights;
		for (int i = 0; i < 40; i++) lights.push_back(Lamp({ 0, 0, 0 }, 5.0f, static_cast<float>(i + 1)));
		LightLists lists;
		lists.Update(lights);
		const uint32_t entry = lists.Find({ 1, 1, 1 });
		CHECK(lists.GetData()[LightLists::FirstOf(entry)] == 39 && LightLists::CountOf(entry) == 40, "strongest first");
	}
	{
		// More in one place than an entry can count: the strongest stay, and it is still a list
		std::vector<ListedLight> lights(1, Sun());
		for (int i = 0; i < 3000; i++) lights.push_back(Lamp({ 0, 0, 0 }, 5.0f, static_cast<float>(i + 1)));
		LightLists lists;
		lists.Update(lights);
		const uint32_t entry = lists.Find({ 1, 1, 1 }), first = LightLists::FirstOf(entry);
		CHECK((entry >> 31) == 0 && LightLists::CountOf(entry) == 2047 && first + 2047 <= lists.GetData().size(), "too many for a list");
		CHECK(lists.GetData()[first] == 0 && lists.GetData()[first + 1] == 3000, "the sun and the strongest are in it");
	}
	printf("%d passed, %d failed\n", pass, fail);
	return fail ? 1 : 0;
}

}

static LunexTests::Registrar s_Register("LightLists", &Suite_LightLists::RunSuite);
