// Water: where it is and how it moves (Physics/Water)
#include "../Suite.h"
#include "Physics/Water/WaterField.h"
#include "Physics/Water/WaterShape.h"
#include "Terrain/WaterBed.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace Suite_Water {

	using namespace Lunex;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }
	static void Within(float value, float from, float to, const char* what) {
		if (value >= from && value <= to) g_Pass++; else { g_Fail++; printf("FAIL %s: %g is not in %g..%g\n", what, value, from, to); }
	}
	static constexpr float kStep = 1.0f / 60.0f;

	static void Box(std::vector<glm::vec3>& out, const glm::vec3& lo, const glm::vec3& hi) {
		const auto p = [&](int c) { return glm::vec3(c & 1 ? hi.x : lo.x, c & 2 ? hi.y : lo.y, c & 4 ? hi.z : lo.z); };
		// (seen from outside, counterclockwise)
		for (int i : { 0,1,4, 1,5,4, 2,6,3, 3,6,7, 0,4,2, 2,4,6, 1,3,5, 3,7,5, 0,2,1, 1,2,3, 4,5,6, 5,7,6 }) out.push_back(p(i));
	}

	static void Shapes() {
		const glm::mat4 place = glm::rotate(glm::translate(glm::mat4(1.0f), { 5.0f, 2.0f, -3.0f }), 0.7f, { 0.0f, 1.0f, 0.0f });
		const WaterShape lake = WaterShape::Lake(place, { 10.0f, 6.0f }, 0.25f);
		Check(lake.Across() == 40 && lake.Along() == 24, "a lake of 10 x 6 m in cells of 25 cm");
		glm::vec2 at;
		Check(lake.Find({ 5.0f, 0.0f, -3.0f }, at) && glm::distance(at, glm::vec2(5.0f, 3.0f)) < 1e-3f, "its middle");
		Check(!lake.Find({ 15.0f, 2.0f, -3.0f }, at), "out of it");
		const glm::vec3 p = lake.PointAt({ 1.5f, 4.0f });
		Check(lake.Find(p, at) && glm::distance(at, glm::vec2(1.5f, 4.0f)) < 1e-3f, "there and back");
		Check(std::abs(p.y - 2.0f) < 1e-5f, "a lake is level");
		{	// a basin with a foot in its middle: the ground around it stays dry
			std::vector<float> d(static_cast<size_t>(lake.Across()) * lake.Along(), 0.3f);
			for (int y = 0; y < lake.Along(); y++) for (int x = 0; x < lake.Across(); x++) {
				const float r = glm::distance(glm::vec2(x + 0.5f, y + 0.5f), glm::vec2(20.0f, 12.0f));
				if (r < 2.0f || (r > 8.0f && r < 10.0f)) d[static_cast<size_t>(y) * lake.Across() + x] = 0.0f;
			}
			const std::vector<float> in = lake.OnlyBasins(d, 0.02f);
			Check(in[12 * 40 + 25] == 0.3f && in[12 * 40 + 20] == 0.0f && in[0] == 0.0f && in[12 * 40 + 32] == 0.0f, "only what a basin holds");
			Check(lake.OnlyBasins(std::vector<float>(d.size(), 0.0f), 0.02f) == std::vector<float>(d.size(), 0.0f), "nothing to fill");
		}
		Check(WaterShape::Lake(glm::mat4(1.0f), { 400.0f, 400.0f }, 0.1f).CellCount() <= WaterShape::kMaxCells, "a huge one has larger cells");

		// Half a turn of 10 m of radius, going down 2 m
		std::vector<glm::vec3> line;
		for (int i = 0; i <= 64; i++) { const float a = 3.14159265f * i / 64.0f; line.push_back({ 10.0f * std::cos(a), 2.0f - 2.0f * i / 64.0f, -10.0f * std::sin(a) }); }
		const WaterShape river = WaterShape::River(line, 4.0f, 0.25f);
		Check(!river.Folds() && river.Rises() < 1e-4f, "a wide bend is all right");
		float worst = 0.0f;
		int missed = 0;
		for (int y = 1; y < 40; y++) for (int x = 1; x < 8; x++) {
			const glm::vec2 in(x * 0.5f, river.Size().y * y / 40.0f);
			if (river.Find(river.PointAt(in) - glm::vec3(0.0f, 0.3f, 0.0f), at)) worst = std::max(worst, glm::distance(at, in)); else missed++;
		}
		Check(missed == 0, "every place of a river is found");
		Within(worst, 0.0f, 0.12f, "and it is the one that it was");
		Check(!river.Find({ 0.0f, 1.0f, 0.0f }, at), "inside the bend there is no river");
		Check(WaterShape::River(line, 24.0f, 0.5f).Folds(), "wider than its bend");
		std::reverse(line.begin(), line.end());
		Within(WaterShape::River(line, 4.0f, 0.25f).Rises(), 1.9f, 2.1f, "upstream");
		// A fall
		const WaterShape fall = WaterShape::River({ { 0, 5, 0 }, { 0, 5, -4 }, { 0, 0, -4 }, { 0, 0, -8 } }, 2.0f, 0.25f);
		bool numbers = true;
		for (const auto& row : fall.Rows()) numbers &= std::isfinite(row.Up.x + row.Right.x) && std::abs(glm::length(row.Up) - 1.0f) < 1e-3f && std::abs(row.Right.x - 1.0f) < 1e-3f;
		Check(numbers, "straight down it keeps facing the same way");
		Check(WaterShape::River({ { 0, 0, 0 }, { 0, 0, 0 } }, 2.0f, 0.25f).Empty(), "a river without length is not one");
	}

	static void Ground() {
		const WaterShape lake = WaterShape::Lake(glm::mat4(1.0f), { 8.0f, 8.0f }, 0.25f);
		std::vector<glm::vec3> world;
		Box(world, { -10, -2, -10 }, { 10, -1, 10 });          // the bottom, 1 m down
		Box(world, { -1, -1, -1 }, { 1, 0.5f, 1 });            // a rock that comes out
		Box(world, { 2, -1, 2 }, { 3, -0.4f, 3 });             // a stone under it
		Box(world, { -4, 0.6f, -3.5f }, { 4, 0.8f, -2.5f });   // a bridge
		const std::vector<float> d = lake.Depths(world, 3.0f);
		const auto at = [&](float x, float z) { glm::vec2 p; lake.Find({ x, 0, z }, p); return d[static_cast<size_t>(p.y / 0.25f) * lake.Across() + static_cast<size_t>(p.x / 0.25f)]; };
		Within(at(3.1f, -1.1f), 0.99f, 1.01f, "over the bottom");
		Within(at(0.1f, 0.1f), 0.0f, 0.0f, "in the rock");
		Within(at(2.6f, 2.6f), 0.39f, 0.41f, "over the stone");
		Within(at(0.1f, -3.1f), 0.99f, 1.01f, "under the bridge");
		Within(lake.Depths({}, 3.0f)[5], 3.0f, 3.0f, "without ground, as deep as it says");
	}

	static void Waves() {
		// A long channel: how fast the first crest goes
		for (float depth : { 0.5f, 2.0f }) {
			WaterField f;
			f.Build(8, 400, glm::vec2(0.25f), std::vector<float>(8 * 400, depth));
			WaterField::Settings s;
			s.Damping = 0.0f;
			for (int x = 0; x < 8; x++) f.Splash({ x * 0.25f + 0.125f, 50.0f }, 1.0f, 0.05f, 0.0f);
			const auto crest = [&] {
				int best = 200;
				for (int y = 201; y < 398; y++) if (f.Heights()[y * 8 + 4] > f.Heights()[best * 8 + 4]) best = y;
				return best * 0.25f;
			};
			for (int i = 0; i < 90; i++) f.Step(kStep, s);
			const float a = crest();
			for (int i = 0; i < 180; i++) f.Step(kStep, s);
			const float speed = (crest() - a) / 3.0f, should = std::sqrt(9.81f * depth);
			Within(speed, should * 0.93f, should * 1.05f, "waves go as fast as the depth lets them");
		}
		// Nothing is made nor lost in a closed pool, whatever is done to it
		WaterField f;
		f.Build(40, 40, glm::vec2(0.25f), std::vector<float>(1600, 1.0f));
		WaterField::Settings s;
		f.Splash({ 5.0f, 5.0f }, 1.0f, 0.3f, 0.0f);
		const double before = f.Volume();
		for (int i = 0; i < 600; i++) f.Step(kStep, s);
		Within(static_cast<float>(f.Volume() / before), 0.999f, 1.001f, "it keeps its volume");
		for (int i = 0; i < 6000 && !f.Quiet(); i++) f.Step(kStep, s);
		Check(f.Quiet(), "it ends up still");
		// A body goes in: the water rises by its volume, and goes back when it leaves
		f.Calm();
		for (int i = 0; i < 1200; i++) { for (int k = 0; k < 16; k++) f.Displace({ 5.0f + (k & 3) * 0.25f, 5.0f + (k >> 2) * 0.25f }, 0.5f / 16.0f); f.Step(kStep, s); }
		Within(static_cast<float>(f.Volume()), 0.49f, 0.51f, "what goes in raises it");
		for (int i = 0; i < 1200; i++) f.Step(kStep, s);
		Within(static_cast<float>(f.Volume()), -0.01f, 0.01f, "and what leaves lowers it");
		// Abuse
		uint32_t seed = 7;
		const auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 16777216.0f; };
		for (int i = 0; i < 2000; i++) {
			f.Splash({ rnd() * 10, rnd() * 10 }, rnd() * 3, rnd() * 4 - 2, 1.0f);
			f.Push({ 5, 5 }, { std::nanf(""), INFINITY });   // (what a density of 0 gives)
			f.Push({ rnd() * 10, rnd() * 10 }, { rnd() * 100 - 50, rnd() * 100 - 50 });
			f.Displace({ rnd() * 10, rnd() * 10 }, rnd() * 3);
			f.Step(kStep, s);
		}
		float most = 0.0f;
		for (float h : f.Heights()) most = std::isfinite(h) ? std::max(most, std::abs(h)) : 1e9f;
		Within(most, 0.0f, 1.01f, "it does not blow up");
	}

	static void Currents() {
		// 8 m wide, 40 long, a rock of 2 x 2 in the middle and a narrow piece at 30 m
		constexpr int W = 32, L = 160;
		std::vector<float> depth(W * L, 1.0f);
		for (int y = 60; y < 68; y++) for (int x = 12; x < 20; x++) depth[y * W + x] = 0.0f;
		for (int y = 120; y < 128; y++) for (int x = 0; x < W; x++) if (x < 8 || x >= 24) depth[y * W + x] = 0.0f;
		WaterField f;
		f.Build(W, L, glm::vec2(0.25f), depth);
		const auto t = std::chrono::high_resolution_clock::now();
		f.SetCurrent(1.0f, {});
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - t).count();
		const auto flow = [&](int y) { float sum = 0.0f; for (int x = 0; x < W; x++) sum += f.Current()[y * W + x].y * depth[y * W + x] * 0.25f; return sum; };
		const float whole = flow(20);
		Within(whole, 6.5f, 8.1f, "what goes through it");
		for (int y : { 40, 58, 64, 70, 100, 124, 150 }) Within(flow(y) / whole, 0.97f, 1.03f, "the same goes through every line");
		Within(f.Current()[124 * W + 16].y / f.Current()[20 * W + 16].y, 1.7f, 2.4f, "twice as fast through half the room");
		Check(f.Current()[64 * W + 16] == glm::vec2(0.0f), "nothing through the rock");
		Check(f.Current()[59 * W + 13].x < -0.1f && f.Current()[59 * W + 18].x > 0.1f, "it parts before the rock");
		Check(f.Current()[59 * W + 16].y < 0.5f * f.Current()[20 * W + 16].y, "and slows down there");
		f.Calm();
		Check(f.Height({ 4.1f, 14.8f }) > f.Height({ 2.0f, 16.0f }) + 0.01f, "it piles up before the rock and dips by its sides");
		WaterField::Settings s;
		s.OpenEnds = true;
		float most = 0.0f;
		for (int i = 0; i < 1800; i++) f.Step(kStep, s);
		for (float h : f.Heights()) most = std::max(most, std::isfinite(h) ? std::abs(h) : 1e9f);
		Within(most, 0.0f, 0.45f, "half a minute of river");
		// Foam goes with the current
		WaterField g;
		g.Build(W, L, glm::vec2(0.25f), std::vector<float>(W * L, 1.0f));
		g.SetCurrent(1.0f, {});
		g.Calm();
		g.Splash({ 4.0f, 10.0f }, 1.0f, 0.0f, 1.0f);
		s.FoamLife = 100.0f;
		for (int i = 0; i < 600; i++) g.Step(kStep, s);
		float sum = 0.0f, at = 0.0f;
		for (int y = 0; y < L; y++) for (int x = 0; x < W; x++) { const float v = g.Foams()[y * W + x]; sum += v; at += v * (y + 0.5f) * 0.25f; }
		Within(at / sum, 19.0f, 21.0f, "foam travels 10 m in 10 s at 1 m/s");
		// Falling it goes faster and breaks
		std::vector<float> slope(L + 1, 0.0f);
		for (int y = 80; y < 100; y++) slope[y] = 1.0f;
		g.SetCurrent(1.0f, slope);
		Check(g.Velocity({ 4.0f, 22.0f }).y > 2.5f && g.Velocity({ 4.0f, 10.0f }).y < 1.2f, "faster down a slope");
		// A dam: it has nowhere to go
		std::vector<float> dam(W * L, 1.0f);
		for (int x = 0; x < W; x++) dam[80 * W + x] = 0.0f;
		g.Build(W, L, glm::vec2(0.25f), dam);
		g.SetCurrent(1.0f, {});
		bool numbers = true;
		for (const glm::vec2& v : g.Current()) numbers &= std::isfinite(v.x + v.y) && glm::length(v) <= 5.01f;
		Check(numbers, "a dam across it");
		printf("    current of %d cells: %.1f ms\n", W * L, ms);
	}

	// The bed that is dug for it in a terrain
	static void Bed() {
		const glm::mat4 place = glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 1.0f, -2.0f));
		std::vector<glm::vec3> line;
		for (int i = 0; i <= 40; i++) line.push_back({ -20.0f + i, 2.0f - 0.05f * i, 4.0f * std::sin(i * 0.15f) });
		const WaterShape river = WaterShape::River(line, 4.0f, 0.25f), lake = WaterShape::Lake(glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 0.5f, 0.0f)), { 12.0f, 8.0f }, 0.25f);
		const auto world = [&](const Terrain::Heightfield& h, const glm::vec3& p) { return h.HeightAt({ p.x - 3.0f, p.z + 2.0f }) + 1.0f; };
		for (const float ground : { 4.0f, 1.0f, -1.0f }) {   // higher than the water, across it, lower
			Terrain::Heightfield h(257, 64.0f);
			h.Fill(ground - 1.0f);
			Check(!Terrain::DigWaterBed(h, place, river, 1.2f).IsEmpty(), "a bed is dug");
			float shallow = 10.0f, bank = 10.0f;
			for (float along = 2.0f; along < river.Size().y - 2.0f; along += 0.5f) {
				const auto row = river.RowAt(along);
				shallow = std::min(shallow, row.Center.y - world(h, row.Center));
				for (const float side : { -1.0f, 1.0f }) bank = std::min(bank, world(h, row.Center + row.Right * side * 2.2f) - row.Center.y);
			}
			Check(shallow > 1.0f && shallow < 1.35f, "the bed is as deep as the water");
			Check(bank > -0.05f, "its banks are not lower than the water");
			Within(world(h, { 25.0f, 0.0f, 25.0f }), ground - 1e-3f, ground + 1e-3f, "far from it the ground stays");
			const auto once = h.GetHeights();
			Terrain::DigWaterBed(h, place, river, 1.2f);
			float again = 0.0f;
			for (size_t i = 0; i < once.size(); i++) again = std::max(again, std::abs(once[i] - h.GetHeights()[i]));
			Check(again < 2e-3f, "digging twice is digging once");
		}
		Terrain::Heightfield h(257, 64.0f);
		Terrain::DigWaterBed(h, place, lake, 2.0f);
		Within(world(h, { 3.0f, 0.0f, 0.0f }), -1.55f, -1.45f, "the middle of a lake");
		Check(world(h, { 9.1f, 0.0f, 0.0f }) > 0.5f && world(h, { 3.0f, 0.0f, 4.2f }) > 0.5f, "a lake has a shore all round");
		Terrain::Heightfield away(65, 10.0f);
		Check(Terrain::DigWaterBed(away, glm::translate(glm::mat4(1.0f), glm::vec3(500.0f, 0.0f, 0.0f)), lake, 2.0f).IsEmpty(), "a terrain somewhere else is left alone");
		Check(Terrain::DigWaterBed(h, glm::mat4(0.0f), lake, 2.0f).IsEmpty() && Terrain::DigWaterBed(h, place, WaterShape(), 2.0f).IsEmpty(), "nothing to dig");
	}

	static void Cost() {
		for (int side : { 64, 128, 256 }) {
			WaterField f;
			f.Build(side, side, glm::vec2(0.25f), std::vector<float>(side * side, 1.0f));
			auto t = std::chrono::high_resolution_clock::now();
			f.SetCurrent(1.0f, {});
			const double solve = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - t).count();
			f.Splash({ 5.0f, 5.0f }, 2.0f, 0.2f, 1.0f);
			WaterField::Settings s;
			t = std::chrono::high_resolution_clock::now();
			for (int i = 0; i < 60; i++) f.Step(kStep, s);
			const double river = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - t).count() / 60.0;
			f.SetCurrent(0.0f, {});
			f.Splash({ 5.0f, 5.0f }, 2.0f, 0.2f, 1.0f);
			t = std::chrono::high_resolution_clock::now();
			for (int i = 0; i < 60; i++) f.Step(kStep, s);
			const double lake = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - t).count() / 60.0;
			printf("    %d cells: river %.2f ms, lake %.2f ms a step; its current %.0f ms\n", side * side, river, lake, solve);
		}
	}

	static int Run() {
		g_Pass = g_Fail = 0;
		Shapes(); Ground(); Waves(); Currents(); Bed(); Cost();
		printf("Water: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}
	static LunexTests::Registrar s_Registrar("Water", Run);

}
