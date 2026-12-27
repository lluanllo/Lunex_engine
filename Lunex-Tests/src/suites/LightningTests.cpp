// The lightning of the clouds: how many, where, how long they shine, the ones that a game asks for
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Sky/Lightning.h"

#include <cmath>
#include <cstdio>
#include <set>

namespace Suite_Lightning {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;
	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	int Run() {
		WorldClouds::State& clouds = WorldClouds::Get();
		clouds = {};
		WorldLightning::Reset();
		clouds.Enabled = true;
		clouds.Params.Coverage = 0.9f;
		WorldLightning::Advance(1.0f);
		Check(!WorldLightning::Now(), "no lightning unless it is asked for");

		// Ten minutes at 12 a minute, 60 frames a second
		clouds.Params.Lightning = 12.0f;
		std::set<uint64_t> seen;
		std::set<uint64_t> announced;
		int bolts = 0, sudden = 0;
		float brightest = 0.0f;
		bool covered = true, around = true, ends = true;
		uint64_t last = 0;
		for (int i = 0; i < 36000; i++) {
			WorldLightning::Advance(1.0f / 60.0f);
			const LightningStrike* s = WorldLightning::Now();
			if (!s) continue;
			if (s->Age < 0.0f) { announced.insert(s->ID); continue; }
			brightest = std::max(brightest, s->Brightness());
			if (s->ID == last) continue;
			last = s->ID;
			seen.insert(s->ID);
			sudden += announced.count(s->ID) ? 0 : 1;
			bolts += s->Bolt;
			covered &= CloudWeather::At(clouds.Params, clouds.Drift, nullptr, { s->At.x, s->At.z }) >= 0.45f;
			around &= std::abs(s->At.x) <= 8000.0f && std::abs(s->At.z) <= 8000.0f && s->At.y > 1500.0f && s->At.y < 4000.0f;
			LightningStrike end = *s;
			end.Age = Lightning::kLongest;
			ends &= end.Brightness() < 1e-3f && (!s->Bolt || s->Foot.y == 0.0f);
		}
		printf("%zu in ten minutes, %d reach the ground, brightest %.2f\n", seen.size(), bolts, brightest);
		Check(seen.size() >= 100 && seen.size() <= 121, "as many as asked for");
		Check(bolts > 35 && bolts < 85, "about half of them reach the ground");
		Check(sudden == 0, "each is known before it shines");
		Check(brightest > 0.8f && brightest <= 1.0f, "their brightness goes up to 1");
		Check(covered && around, "they are inside clouds, around the one who looks");
		Check(ends, "they are dark at the end");

		// The same storm on two machines
		const auto a = Lightning::Plan(clouds.Params, clouds.Drift, nullptr, 77, { 0.0f, 0.0f, 0.0f }), b = Lightning::Plan(clouds.Params, clouds.Drift, nullptr, 77, { 30.0f, 0.0f, -20.0f });
		Check(a && b && a->At == b->At && a->Seed == b->Seed, "two players side by side see the same one");
		const auto there = Lightning::Plan(clouds.Params, clouds.Drift, nullptr, 77, { 160000.0f, 0.0f, 0.0f });
		Check(!there || std::abs(there->At.x - 160000.0f) <= 8001.0f, "it goes where the player goes");
		clouds.Params.Coverage = 0.0f;
		Check(!Lightning::Plan(clouds.Params, clouds.Drift, nullptr, 77, glm::vec3(0.0f)), "none in a clear sky");

		// The painted map: a clear sky with clouds only in the north west
		auto map = std::make_shared<CloudMap>();
		for (int y = 0; y < CloudMap::kSize; y++)
			for (int x = 0; x < CloudMap::kSize; x++) map->Pixels[y * CloudMap::kSize + x] = glm::u8vec2(x < 128 && y < 128 ? 255 : 0, 128);
		const auto cover = [&](float x, float z) { return CloudWeather::At(clouds.Params, clouds.Drift, map.get(), { x, z }); };
		Check(cover(-5000.0f, -5000.0f) > 0.99f, "painted clouds are there though the settings say none");
		Check(cover(5000.0f, -5000.0f) < 0.01f && cover(-5000.0f, 5000.0f) < 0.01f, "and nowhere else: x to the east, z to the south");
		clouds.Params.Coverage = 1.0f;
		Check(cover(5000.0f, 5000.0f) < 0.01f, "a painted clear sky is clear though the settings say covered");
		Check(std::abs(cover(30000.0f, 0.0f) - CloudWeather::At(clouds.Params, clouds.Drift, nullptr, { 30000.0f, 0.0f })) < 1e-4f, "out of the map the settings rule");
		clouds.Params.MapCenter = { 10000.0f, 10000.0f };
		Check(cover(5000.0f, 5000.0f) > 0.99f, "the map is where its center says");
		clouds.Params.MapCenter = glm::vec2(0.0f);
		bool inside = true;
		int found = 0;
		for (uint64_t slot = 0; slot < 200; slot++)
			if (const auto s = Lightning::Plan(clouds.Params, clouds.Drift, map.get(), slot, glm::vec3(0.0f))) { found++; inside &= s->At.x < 400.0f && s->At.z < 400.0f; }
		Check(found > 150 && inside, "lightning only where clouds are painted");
		clouds.Params.Coverage = 0.0f;

		// Called ones, one after another, also without a storm
		clouds.Params.Lightning = 0.0f;
		WorldLightning::Reset();
		WorldLightning::Strike({ 100.0f, 5.0f, 200.0f }, 2.0f);
		WorldLightning::Strike({ -100.0f, 5.0f, 200.0f });
		const LightningStrike* now = WorldLightning::Now();
		Check(now && now->Bolt && now->Foot == glm::vec3(100.0f, 5.0f, 200.0f) && now->Power == 2.0f && now->Brightness() == 0.0f, "a called one ends where it is told");
		WorldLightning::Advance(0.13f);
		Check(WorldLightning::Now() && WorldLightning::Now()->Brightness() > 0.5f, "it shines at once");
		WorldLightning::Advance(1.0f);
		Check(WorldLightning::Now() && WorldLightning::Now()->Foot.x == -100.0f, "then the next one");
		WorldLightning::Advance(1.2f);
		Check(!WorldLightning::Now(), "and no more");
		for (int i = 0; i < 100; i++) WorldLightning::Strike(glm::vec3(0.0f));
		Check(WorldLightning::Get().Called.size() == 16, "a script that asks for them every frame does not fill the memory");

		WorldLightning::Reset();
		clouds = {};
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail != 0;
	}

	static LunexTests::Registrar s_Registrar("Lightning", Run);
}
