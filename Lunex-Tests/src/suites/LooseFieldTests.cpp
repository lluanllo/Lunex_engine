// Snow and sand on the ground (Physics/Loose/LooseField): nothing is lost, it stands at its angle, it packs and it holds

#include "../Suite.h"
#include "Physics/Loose/LooseField.h"
#include "Physics/Loose/LooseGrains.h"
#include "Physics/Loose/LooseMesh.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>

using namespace Lunex;

namespace Suite_LooseField {

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }

	static LooseField::Material Sand() { return {}; }
	static LooseField::Material Snow() { return { 45.0f, 65.0f, 0.7f, 3000.0f, 0.05f, 120.0f, 0.5f }; }

	static LooseField Flat(int side, float cell, float thick, const LooseField::Material& of) {
		LooseField f;
		const size_t count = static_cast<size_t>(side) * side;
		f.Make(side, side, cell, std::vector<float>(count, 0.0f), std::vector<float>(count, thick), of);
		return f;
	}
	// The corners of a box, seen as triangles
	static std::vector<glm::vec3> Box(const glm::vec3& lo, const glm::vec3& hi) {
		const auto quad = [](std::vector<glm::vec3>& o, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) { o.insert(o.end(), { a, b, c, a, c, d }); };
		std::vector<glm::vec3> o;
		quad(o, { lo.x, lo.y, lo.z }, { hi.x, lo.y, lo.z }, { hi.x, lo.y, hi.z }, { lo.x, lo.y, hi.z });
		quad(o, { lo.x, hi.y, lo.z }, { hi.x, hi.y, lo.z }, { hi.x, hi.y, hi.z }, { lo.x, hi.y, hi.z });
		return o;
	}
	static float Steepest(const LooseField& f) {
		float most = 0.0f;
		for (int z = 0; z < f.Along(); z++) for (int x = 0; x + 1 < f.Across(); x++)
			if (f.Thick(x, z) > 0.02f && f.Thick(x + 1, z) > 0.02f) most = std::max(most, std::abs(f.Top(x, z) - f.Top(x + 1, z)) / f.Cell());
		return glm::degrees(std::atan(most));
	}

	static int Run() {
		g_Pass = g_Fail = 0;
		{
			// A heap that is poured stands at its angle, and all of it is still there
			LooseField f = Flat(96, 0.05f, 0.0f, Sand());
			f.Pour({ 2.4f, 2.4f }, 0.3f, 0.3f);
			const double before = f.Mass();
			Check(std::abs(before - 0.3) < 1e-3, "what is poured is what there is");
			f.Settle(4000);
			Check(f.AwakeTiles() == 0, "a heap comes to rest");
			Check(std::abs(f.Mass() - before) < 1e-3, "sliding loses nothing");
			const float angle = Steepest(f);
			Check(angle > 26.0f && angle < 38.0f, "sand stands at about 34 degrees");
			Check(f.Top(47, 47) > 0.3f, "and it is a heap");
		}
		{
			// Behind a wall that is taken away
			LooseField f = Flat(96, 0.05f, 0.0f, Sand());
			std::vector<float> bed(96 * 96, 0.0f), thick(96 * 96, 0.0f);
			for (int z = 0; z < 96; z++) for (int x = 0; x < 40; x++) thick[static_cast<size_t>(z) * 96 + x] = 0.6f;
			f.Make(96, 96, 0.05f, bed, thick, Sand());
			LooseField::Print wall;
			Check(f.Cover(Box({ 2.0f, 0.0f, -1.0f }, { 2.2f, 1.0f, 6.0f }), wall), "the wall is over it");
			const double before = f.Mass();
			f.WakeAll();
			for (int i = 0; i < 300; i++) { f.Block(wall); f.Step(1.0f / 60.0f); f.ClearBlocked(); }
			Check(f.Thick(39, 48) > 0.55f && f.Thick(46, 48) < 1e-3f, "a wall holds it");
			f.WakeAll();
			f.Settle(4000);
			Check(f.Thick(39, 48) < 0.45f && f.Thick(44, 48) > 0.1f, "without the wall it falls");
			Check(std::abs(f.Mass() - before) < 2e-3, "nothing is lost behind the wall");
		}
		{
			// Snow packs under a weight and does not come back
			LooseField f = Flat(64, 0.05f, 0.3f, Snow());
			const double before = f.Mass();
			LooseField::Print box;
			Check(f.Cover(Box({ 1.0f, 0.15f, 1.0f }, { 1.5f, 0.65f, 1.5f }), box), "a box is over the snow");
			const LooseField::Pressed p = f.Press(box, glm::vec2(0.0f));
			Check(p.Volume > 0.03f && p.Volume < 0.045f && p.Work > 0.0f, "it takes the place of 0.0375 cubic metres");
			Check(std::abs(f.Thick(25, 25) - 0.15f) < 1e-3f, "down to the box");
			Check(f.Packed(25, 25) > 0.5f && f.Packed(40, 40) < 0.01f, "packed under it, loose away from it");
			Check(std::abs(f.Mass() - before) < 1e-3, "packing loses nothing");
			f.Settle(2000);
			Check(f.Thick(25, 25) < 0.2f, "the print stays");
			std::vector<LooseField::Contact> at;
			f.Contacts(box, 12, at);
			Check(!at.empty() && at.size() <= 12 && at[0].Holds > 6000.0f, "and what is packed holds more");
			Check(at.empty() || at[0].Normal.y > 0.99f, "straight up under a flat box");
		}
		{
			// Sand goes to the sides
			LooseField f = Flat(64, 0.05f, 0.3f, Sand());
			const double before = f.Mass();
			LooseField::Print box;
			f.Cover(Box({ 1.0f, 0.2f, 1.0f }, { 1.5f, 0.7f, 1.5f }), box);
			f.Press(box, glm::vec2(0.0f));
			Check(f.Top(19, 25) > 0.31f, "a rim round it");
			Check(std::abs(f.Mass() - before) < 1e-3, "the rim is what was under it");
			LooseField g = Flat(64, 0.05f, 0.3f, Sand());
			g.Press(box, glm::vec2(2.0f, 0.0f));
			Check(g.Top(30, 25) > g.Top(19, 25) + 0.02f, "ahead of it when it moves");
		}
		{
			// Feet
			LooseField f = Flat(64, 0.04f, 0.3f, Snow());
			f.Step({ 1.0f, 1.0f }, { 0.0f, 1.0f }, { 0.05f, 0.14f }, 0.0f, 20000.0f);
			const float deep = 0.3f - f.Thick(24, 24);
			Check(deep > 0.08f && deep < 0.25f, "a foot sinks in the snow until it holds it");
			f.Step({ 1.0f, 1.0f }, { 0.0f, 1.0f }, { 0.05f, 0.14f }, 0.0f, 20000.0f);
			Check(0.3f - f.Thick(24, 24) < deep + 0.02f, "and no more the second time");
			LooseField g = Flat(64, 0.04f, 0.3f, Snow());
			g.Step({ 1.0f, 1.0f }, { 0.0f, 1.0f }, { 0.05f, 0.14f }, 0.0f, 2000.0f);
			Check(g.Thick(24, 24) > 0.299f, "what is light walks over it");
		}
		{
			// It falls, on everything but under what covers it, and it melts
			LooseField f = Flat(64, 0.05f, 0.0f, Snow());
			LooseField::Print roof;
			f.Cover(Box({ 1.0f, 0.5f, 1.0f }, { 2.0f, 0.6f, 2.0f }), roof);
			for (int i = 0; i < 1200; i++) { f.Block(roof); f.Step(1.0f / 60.0f, 0.005f); f.ClearBlocked(); }
			Check(std::abs(f.Thick(5, 5) - 0.1f) < 0.012f, "20 s at 5 mm each make 10 cm");
			Check(f.Thick(30, 30) < 0.01f, "none under a roof");
			for (int i = 0; i < 3000; i++) f.Step(1.0f / 60.0f, -0.005f);
			Check(f.Thick(5, 5) < 1e-3f, "and it melts");
		}
		{
			// A blast, a buried thing, what is out of it
			LooseField f = Flat(64, 0.05f, 0.5f, Sand());
			const double before = f.Mass();
			const float out = f.Dig({ 1.6f, 1.6f }, 0.6f, 0.4f);
			Check(out > 0.1f && f.Thick(32, 32) < 0.15f && f.Top(47, 32) > 0.5f, "a hole with its rim");
			Check(f.Mass() < before && f.Mass() > before - 0.3 * out, "and a part of it flies away");
			LooseField g = Flat(64, 0.05f, 0.5f, Sand());
			LooseField::Print in;
			g.Cover(Box({ 1.0f, 0.1f, 1.0f }, { 1.3f, 0.3f, 1.3f }), in);
			Check(g.Press(in, glm::vec2(0.0f)).Volume == 0.0f, "what is buried does not dig");
			LooseField::Print off;
			Check(!g.Cover(Box({ 10.0f, 0.0f, 10.0f }, { 11.0f, 1.0f, 11.0f }), off) && off.Empty(), "what is out of it does not touch it");
			LooseField::Print edge;
			g.Cover(Box({ -1.0f, 0.2f, -1.0f }, { 0.3f, 1.0f, 0.3f }), edge);
			g.Press(edge, glm::vec2(-1.0f, 0.0f));
			Check(std::isfinite(g.Mass()), "at a corner of it");
			LooseField none;
			none.Step(0.1f, 1.0f);
			none.Pour({ 0.0f, 0.0f }, 1.0f, 1.0f);
			float h, t;
			Check(!none.TopAt({ 0.0f, 0.0f }, h, t) && none.Mass() == 0.0, "an empty one does nothing");
		}
		{
			// The ground under it
			std::vector<glm::vec3> ground = Box({ -1.0f, -1.0f, -1.0f }, { 9.0f, 0.0f, 9.0f });
			const std::vector<glm::vec3> wall = Box({ 1.0f, 0.0f, 0.0f }, { 1.5f, 0.8f, 3.2f }), roof = Box({ 0.0f, 4.0f, 0.0f }, { 3.2f, 4.1f, 3.2f });
			ground.insert(ground.end(), wall.begin(), wall.end());
			ground.insert(ground.end(), roof.begin(), roof.end());
			const std::vector<float> bed = LooseField::BedOf(ground, 64, 64, 0.05f, -2.0f, 2.0f);
			Check(std::abs(bed[10 * 64 + 5]) < 1e-4f && std::abs(bed[10 * 64 + 25] - 0.8f) < 1e-4f, "the highest there is, and nothing over its reach");
			Check(LooseField::BedOf({}, 4, 4, 0.1f, -2.0f, 2.0f)[3] == -2.0f, "no ground at all");
			LooseField f;
			f.Make(64, 64, 0.05f, bed, std::vector<float>(64 * 64, 0.0f), Sand());
			f.Pour({ 0.8f, 1.6f }, 0.15f, 0.12f);
			f.Settle(3000);
			Check(f.Thick(40, 32) < 1e-3f, "a wall in the ground stops it");
			f.SetBed(LooseField::BedOf(Box({ -1.0f, -1.0f, -1.0f }, { 9.0f, 0.0f, 9.0f }), 64, 64, 0.05f, -2.0f, 2.0f));
			f.Settle(3000);
			printf("    (%.4f thick where the wall was, %.5f cubic metres)\n", f.Thick(24, 32), f.Mass());
			Check(f.Thick(24, 32) > 0.01f && std::abs(f.Mass() - 0.12) < 1e-3, "and it falls when the ground loses it");
		}
		{
			// A crater, and snow that falls
			for (const auto& of : { Snow(), Sand() }) {
				LooseField f = Flat(128, 0.05f, 0.28f, of);
				f.Dig({ 3.2f, 3.2f }, 1.1f, 0.8f);
				int steps = 0;
				do f.Step(1.0f / 60.0f); while (f.AwakeTiles() > 0 && ++steps < 3000);
				printf("    (a crater comes to rest in %d steps)\n", steps);
				Check(steps < 1200, "a crater comes to rest");
			}
			LooseField f = Flat(128, 0.05f, 0.0f, Snow());
			std::vector<float> share(128 * 128, 1.0f);
			for (size_t i = 0; i < share.size() / 2; i++) share[i] = 0.0f;
			f.SetFallShare(share);
			for (int i = 0; i < 1200; i++) f.Step(1.0f / 60.0f, 0.001f);
			Check(f.Thick(5, 5) == 0.0f && std::abs(f.Thick(64, 100) - 0.02f) < 0.002f, "it snows where it is said, as much as it is said");
			for (int i = 0; i < 2400; i++) f.Step(1.0f / 60.0f, -0.001f);
			Check(f.Mass() < 1e-4, "and it melts");
		}
		{
			// What it costs
			LooseField f = Flat(512, 0.05f, 0.3f, Sand());
			LooseField::Print box;
			using Clock = std::chrono::steady_clock;
			const auto ms = [](Clock::time_point a) { return std::chrono::duration<double, std::milli>(Clock::now() - a).count(); };
			auto start = Clock::now();
			for (int i = 0; i < 100; i++) f.Step(1.0f / 60.0f);
			const double still = ms(start) / 100.0;
			start = Clock::now();
			for (int i = 0; i < 100; i++) {
				const float x = 5.0f + 0.05f * static_cast<float>(i);
				f.Cover(Box({ x, 0.15f, 5.0f }, { x + 0.5f, 0.65f, 5.5f }), box);
				f.Press(box, { 3.0f, 0.0f });
				f.Block(box);
				f.Step(1.0f / 60.0f);
				f.ClearBlocked();
			}
			const double box1 = ms(start) / 100.0;
			f.WakeAll();
			start = Clock::now();
			f.Step(1.0f / 60.0f);
			printf("    (512 x 512 cells: still %.3f ms, a box through it %.3f ms, all awake %.3f ms)\n", still, box1, ms(start));
			Check(still < 0.2, "still, it costs nothing");
		}
		{
			// A ski through the snow: lumps fly to both sides, lie there, and nothing is lost
			LooseField::Material snow = Snow();
			snow.Breaks = 0.45f;
			LooseField f = Flat(96, 0.05f, 0.3f, snow);
			LooseGrains g;
			g.SetKind({ 0.035f, 1.0f, 0.0f, 0.5f });
			const double before = f.Mass();
			int most = 0;
			double carried = 0.0;
			for (int i = 0; i < 400; i++) {
				if (i < 40) {
					const float z = 0.8f + 0.08f * static_cast<float>(i);
					LooseField::Print ski;
					f.Cover(Box({ 2.35f, 0.1f, z }, { 2.45f, 0.5f, z + 0.3f }), ski);
					const LooseField::Pressed p = f.Press(ski, { 0.0f, 4.8f });
					f.Drop({ 2.4f, z }, g.Throw(f, { 2.4f, z + 0.15f }, { 0.05f, 0.15f }, { 0.0f, 4.8f }, 1.0f, p.Broken));
					g.Meet(f, ski, { 0.0f, 0.0f, 4.8f });
				}
				g.Step(f, 1.0f / 60.0f, 9.81f);
				f.Step(1.0f / 60.0f);
				most = std::max(most, g.FlyingCount());
			}
			for (const auto& one : g.Flying()) if (one.Alive) carried += one.Volume;
			Check(most > 20 && g.FlyingCount() == 0, "lumps fly and all of them come down");
			Check(g.RestingCount() > 50, "and are there to be seen");
			Check(std::abs(f.Mass() + carried - before) < 1e-3, "what they carried is ground again");
			Check(f.Stirred(45, 40) + f.Stirred(50, 40) > 0.3f && f.Stirred(10, 40) == 0.0f, "stirred up beside the track, smooth away from it");
			const auto mesh = BuildLooseTile(f, 0, glm::mat4(1.0f), { &g, 0.02f, false });
			bool finite = !mesh.Vertices.empty() && mesh.Indices.size() % 3 == 0;
			for (const auto& v : mesh.Vertices) finite &= std::isfinite(v.Position.x + v.Position.y + v.Position.z + v.Normal.x + v.Tangent.x);
			for (uint32_t i : mesh.Indices) finite &= i < mesh.Vertices.size();
			Check(finite, "their mesh is whole");
			const int lying = g.RestingCount();
			for (int i = 0; i < 100; i++) g.Bury(f, 0.002f);
			Check(lying > 0 && g.RestingCount() == 0, "what falls on them covers them");
		}
		{
			// The tiles meet: only the outline of the field is an open edge, though some of them are coarse and others not
			LooseField f = Flat(256, 0.05f, 0.3f, Snow());
			f.Pour({ 6.4f, 6.4f }, 0.3f, 0.2f);
			f.Settle(200);
			std::map<std::tuple<int, int, int>, int> places;
			std::map<std::pair<int, int>, int> uses;
			const auto place = [&](const glm::vec3& p) { return places.try_emplace({ static_cast<int>(std::round(p.x * 1e4f)), static_cast<int>(std::round(p.y * 1e4f)), static_cast<int>(std::round(p.z * 1e4f)) }, static_cast<int>(places.size())).first->second; };
			std::vector<glm::vec3> at;
			size_t triangles = 0, down = 0;
			for (int t = 0; t < f.TilesAcross() * f.TilesAlong(); t++) {
				const auto mesh = BuildLooseTile(f, t, glm::mat4(1.0f), {});
				triangles += mesh.Indices.size() / 3;
				for (size_t i = 0; i < mesh.Indices.size(); i += 3) {
					int id[3];
					for (int k = 0; k < 3; k++) {
						const glm::vec3& p = mesh.Vertices[mesh.Indices[i + k]].Position;
						id[k] = place(p);
						if (at.size() < places.size()) at.push_back(p);
					}
					down += glm::cross(at[id[1]] - at[id[0]], at[id[2]] - at[id[0]]).y <= 0.0f;
					for (int k = 0; k < 3; k++) uses[{ std::min(id[k], id[(k + 1) % 3]), std::max(id[k], id[(k + 1) % 3]) }]++;
				}
			}
			int open = 0, crowded = 0;
			const float inside = f.Size().x - 0.026f;
			for (const auto& [edge, n] : uses) {
				const glm::vec3 m = 0.5f * (at[edge.first] + at[edge.second]);
				if (n == 1) open += m.x > 0.026f && m.z > 0.026f && m.x < inside && m.z < inside;
				crowded += n > 2;
			}
			Check(open == 0 && crowded == 0, "no gap and no wall between tiles");
			Check(down == 0, "all of it faces up");
			Check(triangles < 90000, "and the flat ones are coarse");   // (131,000 with every cell)
			printf("  tiles that meet: %zu triangles\n", triangles);
		}
		{
			// A wind over a layer with a wall across it: a drift grows behind it, and nothing is lost
			LooseField::Material of = Sand();
			of.Drifts = 1.0f;
			const int side = 128;
			const float cell = 0.06f;
			std::vector<float> bed(side * side, 0.0f), thick(side * side, 0.1f);
			for (int z = 40; z < 88; z++) for (int x = 60; x < 63; x++) { bed[z * side + x] = 0.6f; thick[z * side + x] = 0.0f; }
			LooseField f;
			f.Make(side, side, cell, bed, thick, of);
			const double before = f.Mass();
			const auto wind = [](float speed) { return [speed](const glm::vec2&) { return glm::vec2(speed, 0.0f); }; };
			for (int i = 0; i < 120; i++) { f.Blow(1.0f / 60.0f, wind(4.0f), true); f.Step(1.0f / 60.0f); }
			Check(std::abs(f.Thick(100, 20) - 0.1f) < 1e-5f, "a light wind moves nothing");
			std::vector<LooseField::Blown> blown;
			double blows = 0.0, slides = 0.0, awake = 0.0;
			for (int i = 0; i < 3600; i++) {
				const auto start = std::chrono::steady_clock::now();
				f.Blow(1.0f / 60.0f, wind(12.0f), true, &blown);
				const auto then = std::chrono::steady_clock::now();
				f.Step(1.0f / 60.0f);
				blows += std::chrono::duration<double, std::milli>(then - start).count() / 3600.0;
				slides += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - then).count() / 3600.0;
				awake += f.AwakeTiles() / 3600.0;
			}
			Check(!blown.empty(), "a strong one says what it takes");
			Check(std::abs(f.Mass() - before) < 0.002 * before, "what the wind carries is still there");
			const auto mean = [&](int x0, int x1, int z0, int z1) { float s = 0.0f; for (int z = z0; z < z1; z++) for (int x = x0; x < x1; x++) s += f.Thick(x, z); return s / static_cast<float>((x1 - x0) * (z1 - z0)); };
			const float behind = mean(64, 80, 50, 78), open = mean(64, 80, 4, 24);
			Check(behind > 1.3f * open, "a drift grows behind a wall");
			bool fine = true;
			for (int z = 0; z < side; z++) for (int x = 0; x < side; x++) fine = fine && std::isfinite(f.Thick(x, z)) && f.Thick(x, z) >= 0.0f;
			Check(fine, "no cell is left without sense");
			printf("  one minute of wind: %.0f cm behind the wall, %.0f in the open; %.3f ms a step to blow, %.3f to slide, %.1f tiles of 16 awake\n", behind * 100.0f, open * 100.0f, blows, slides, awake);
			// Blown off a place that does not go round, it is gone
			LooseField g = Flat(64, 0.06f, 0.05f, of);
			const double all = g.Mass();
			for (int i = 0; i < 1800; i++) g.Blow(1.0f / 60.0f, wind(14.0f), false);
			Check(g.Mass() < all, "it leaves by the edge");
		}
		printf("LooseField: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("LooseField", Run);
}
