// What holds a broken object together (Physics/Destruction/PieceGraph)
#include "../Suite.h"
#include "Physics/Destruction/PieceGraph.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace Suite_PieceGraph {

	using namespace Lunex;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }

	// A wall of cubes of one metre: x across, y up. Piece = y * wide + x
	static Geo::FractureResult Wall(int wide, int high) {
		Geo::FractureResult r;
		for (int y = 0; y < high; y++) for (int x = 0; x < wide; x++) {
			Geo::FracturePiece p;
			p.Center = glm::vec3(x + 0.5f, y + 0.5f, 0.5f);
			p.Volume = 1.0f;
			r.Pieces.push_back(p);
			const int i = y * wide + x;
			if (x) r.Links.push_back({ i - 1, i, 1.0f, { static_cast<float>(x), y + 0.5f, 0.5f } });
			if (y) r.Links.push_back({ i - wide, i, 1.0f, { x + 0.5f, static_cast<float>(y), 0.5f } });
		}
		return r;
	}
	static std::vector<uint8_t> Floor(int wide, int high) {
		std::vector<uint8_t> a(static_cast<size_t>(wide * high), 0);
		std::fill(a.begin(), a.begin() + wide, uint8_t(1));
		return a;
	}
	static int GroupsOf(const PieceGraph& g, std::vector<int>* out = nullptr) { std::vector<int> v; const int n = g.Groups(v); if (out) *out = v; return n; }

	static int Run() {
		{
			PieceGraph g(Wall(5, 5));
			Check(g.PieceCount() == 25 && g.Links().size() == 40 && GroupsOf(g) == 1, "a wall is one group");
			// The one in the middle hangs from four links of one square metre
			auto o = g.Hit(12, { 2.5f, 2.5f, 0.0f }, 399.0f, 100.0f, false);
			Check(o.Cut == 3 && GroupsOf(g) == 1, "a hit that does not reach leaves it hanging from the last link");
			g = PieceGraph(Wall(5, 5));
			o = g.Hit(12, { 2.5f, 2.5f, 0.0f }, 401.0f, 100.0f, false);
			std::vector<int> group;
			Check(o.Cut == 4 && GroupsOf(g, &group) == 2 && std::count(group.begin(), group.end(), group[12]) == 1, "enough impulse takes out the piece it hits");
			Check(std::abs(o.Used - 401.0f) < 1.1f, "and it spends it");
			g = PieceGraph(Wall(5, 5));
			Check(g.Hit(12, { 2.5f, 2.5f, 0.0f }, 1e6f, 100.0f, false).Cut == 40, "a huge hit breaks it all");
			Check(std::abs(PieceGraph(Wall(5, 5)).Hit(12, { 2.5f, 2.5f, 0.0f }, 1e6f, 100.0f, false).Used - 4000.0f) < 1.0f, "and what it did not need is left over");
			Check(PieceGraph(Wall(2, 2)).Hit(-1, {}, 1e6f, 1.0f, false).Cut == 0, "no piece, no hit");
		}
		{
			PieceGraph g(Wall(2, 1));
			for (int i = 0; i < 100; i++) g.Hit(0, {}, 50.0f, 100.0f, false);
			Check(GroupsOf(g) == 1, "without wear, weak hits do nothing for ever");
			int hits = 0;
			while (GroupsOf(g) == 1 && hits < 100) { g.Hit(0, {}, 30.0f, 100.0f, true); hits++; }
			Check(hits == 4, "with it they add up");
			PieceGraph touch(Wall(2, 1));
			for (int i = 0; i < 1000; i++) touch.Hit(0, {}, 5.0f, 100.0f, true);
			Check(GroupsOf(touch) == 1, "a touch leaves no mark");
		}
		{
			PieceGraph g(Wall(9, 9));
			const auto o = g.Blast({ 4.5f, 4.5f, 0.5f }, 3.0f, 300.0f, 100.0f, false);
			bool near = true;
			for (const auto& l : g.Links()) near &= (l.Health <= 0.0f) == (glm::distance(l.Center, glm::vec3(4.5f, 4.5f, 0.5f)) <= 2.001f);
			Check(o.Cut > 0 && near, "an explosion cuts what is within the reach of its force");
		}
		{
			const auto floor = Floor(5, 10);
			PieceGraph g(Wall(5, 10));
			Check(g.CutOverloaded(floor, 1000.0f, 9100.0f) == 0, "it stands when it bears the nine rows above");
			Check(g.CutOverloaded(floor, 1000.0f, 0.0f) == 0, "0: it bears anything");
			Check(g.CutOverloaded(floor, 1000.0f, 8500.0f) == 5, "the lowest row gives way when it does not");

			Check(std::abs(PieceGraph(Wall(5, 10)).MostCarried(floor, 1000.0f) - 9000.0f) < 1.0f && PieceGraph(Wall(5, 1)).MostCarried(Floor(5, 1), 1000.0f) == 0.0f, "and how much the lowest links carry is known");

			// Four of the five of the second row are gone: the one that is left carries everything
			g = PieceGraph(Wall(5, 10));
			auto cut = [&](int x) { for (int k = 0; k < 4; k++) g.Hit(5 + x, { x + 0.5f, 1.5f, 0.5f }, 401.0f, 100.0f, false); };
			for (int x = 0; x < 4; x++) cut(x);
			int rounds = 0;
			while (g.CutOverloaded(floor, 1000.0f, 20000.0f) > 0 && rounds < 50) rounds++;
			std::vector<int> group;
			GroupsOf(g, &group);
			Check(rounds > 0 && rounds < 50, "what is left under it breaks with the weight, and it ends");
			Check(group[0] != group[49], "and the top is not held any more");
		}
		{
			PieceGraph g(Wall(25, 20));
			const auto floor = Floor(25, 20);
			std::vector<int> group;
			const auto start = std::chrono::steady_clock::now();
			for (int i = 0; i < 200; i++) { g.CutOverloaded(floor, 1000.0f, 1e9f); g.Groups(group); }
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 200.0;
			printf("  500 pieces, weight and groups: %.3f ms\n", ms);
			Check(ms < 1.0, "500 pieces are worked out in less than a millisecond");
			g.CutAll();
			Check(g.Groups(group) == 500, "all of them apart");
		}
		printf("PieceGraph: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("PieceGraph", Run);
}
