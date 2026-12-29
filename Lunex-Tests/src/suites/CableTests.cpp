// The rope of a cable: its shape between two places, how it falls, holds its length and is cut, and its tube
#include "../Suite.h"
#include "stpch.h"
#include "Physics/Cable/CableRope.h"

#include <cmath>
#include <cstdio>

namespace Suite_Cable {

	using namespace Lunex;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}
	bool Near(float a, float b, float e) { return std::fabs(a - b) <= e; }

	float LengthOf(const std::vector<glm::vec3>& p) {
		float sum = 0.0f;
		for (size_t i = 1; i < p.size(); i++) sum += glm::distance(p[i], p[i - 1]);
		return sum;
	}
	glm::vec3 Weight(const glm::vec3&, const glm::vec3&) { return { 0.0f, -9.81f, 0.0f }; }

	void Shapes() {
		const glm::vec3 a(0, 3, 0), b(4, 3, 0), c(3, 1, 4);
		auto level = CableRope::Hang(a, b, 5.0f, 32);
		Check(level.size() == 33 && level.front() == a && level.back() == b, "it goes from one end to the other");
		Check(Near(LengthOf(level), 5.0f, 0.02f), "with its length");
		Check(Near(level[8].y, level[24].y, 1e-3f) && level[16].y < level[8].y, "level ends: the same on both sides, lowest in the middle");
		auto slope = CableRope::Hang(a, c, 7.0f, 40);
		Check(Near(LengthOf(slope), 7.0f, 0.03f) && glm::distance(slope.back(), c) < 1e-3f && glm::distance(slope[39], c) < 0.2f, "ends at different heights");
		auto taut = CableRope::Hang(a, b, 2.0f, 8);
		Check(Near(taut[4].x, 2.0f, 1e-4f) && Near(taut[4].y, 3.0f, 1e-4f), "one that does not reach is straight");
		auto under = CableRope::Hang(a, a - glm::vec3(0, 1, 0), 3.0f, 30);
		Check(Near(LengthOf(under), 3.0f, 0.01f) && Near(under[20].y, 1.0f, 0.01f) && glm::distance(under.back(), a - glm::vec3(0, 1, 0)) < 1e-3f, "one end over the other");
	}

	void Moves() {
		const glm::vec3 a(0, 3, 0), b(4, 3, 0);
		CableRope rope;
		rope.Make(CableRope::Hang(a, b, 5.0f, 24), 5.0f);
		rope.Hold(&a, &b);
		const auto before = rope.Points();
		for (int i = 0; i < 120; i++) rope.Step(1.0f / 60.0f, {}, Weight, {});
		auto after = rope.Points();
		float moved = 0.0f;
		for (size_t i = 0; i < after.size(); i++) moved = std::max(moved, glm::distance(before[i], after[i]));
		Check(moved < 0.05f, "the shape it is given is the one where it rests");
		Check(LengthOf(after) < 5.0f * 1.01f, "and it does not stretch");

		rope.Hold(&a, nullptr);
		for (int i = 0; i < 1200; i++) rope.Step(1.0f / 60.0f, { .Damping = 2.0f }, Weight, {});
		after = rope.Points();
		Check(Near(after.back().x, 0.0f, 0.1f) && Near(after.back().y, -2.0f, 0.1f), "let go at one end it hangs from the other");
		rope.Hold(nullptr, nullptr);
		for (int i = 0; i < 240; i++) rope.Step(1.0f / 60.0f, {}, Weight, [](const glm::vec3&, glm::vec3& to) { if (to.y > -5.0f) return false; to.y = -5.0f; return true; });
		bool on = true;
		for (const glm::vec3& p : rope.Points()) on &= p.y >= -5.001f && p.y < -4.0f;
		Check(on, "and loose it falls to the floor");

		// Ends that go too far: it is a straight line between them, and nothing breaks
		const glm::vec3 far_(9, 3, 0);
		rope.Make(CableRope::Hang(a, b, 5.0f, 24), 5.0f);
		rope.Hold(&a, &far_);
		for (int i = 0; i < 120; i++) rope.Step(1.0f / 60.0f, { .Damping = 2.0f }, Weight, {});
		after = rope.Points();
		Check(Near(rope.Overstretch(), 4.0f, 1e-3f) && Near(after[12].x, 4.5f, 0.2f) && glm::distance(after.back(), far_) < 1e-3f, "pulled more than it reaches");

		CableRope stiff, soft;
		for (CableRope* r : { &stiff, &soft }) { r->Make(CableRope::Hang(a, a + glm::vec3(2, 0, 0), 2.0f, 12), 2.0f); r->Hold(&a, nullptr); }
		for (int i = 0; i < 20; i++) { stiff.Step(1.0f / 60.0f, { .Stiffness = 1.0f }, Weight, {}); soft.Step(1.0f / 60.0f, {}, Weight, {}); }
		bool finite = true;
		for (const glm::vec3& p : stiff.Points()) finite &= std::isfinite(p.x + p.y + p.z);
		Check(finite && LengthOf(stiff.Points()) < 2.1f, "a stiff one holds too");
	}

	void Cut() {
		const glm::vec3 a(0, 3, 0), b(4, 3, 0);
		CableRope rope;
		rope.Make(CableRope::Hang(a, b, 5.0f, 20), 5.0f);
		rope.Hold(&a, &b);
		CableRope other = rope.CutAt(0.25f);
		Check(Near(rope.Length(), 1.25f, 1e-3f) && Near(other.Length(), 3.75f, 1e-3f), "two parts with its length between them");
		for (int i = 0; i < 900; i++) { rope.Step(1.0f / 60.0f, { .Damping = 2.0f }, Weight, {}); other.Step(1.0f / 60.0f, { .Damping = 2.0f }, Weight, {}); }
		Check(Near(rope.Points().back().y, 1.75f, 0.05f) && Near(rope.Points().back().x, 0.0f, 0.1f), "one hangs from its beginning");
		Check(Near(other.Points().front().y, -0.75f, 0.05f) && Near(other.Points().front().x, 4.0f, 0.1f), "the other from its end");
	}

	void Hands() {
		const glm::vec3 a(0, 3, 0), b(4, 3, 0);
		CableRope rope;
		rope.Make(CableRope::Hang(a, b, 5.0f, 20), 5.0f);
		rope.Hold(&a, &b);
		rope.Grab(10);
		rope.MoveHand({ 2, 1.9f, 1 });
		for (int i = 0; i < 120; i++) rope.Step(1.0f / 60.0f, {}, Weight, {});
		Check(glm::distance(rope.At(10), glm::vec3(2, 1.9f, 1)) < 0.02f, "a point of it goes where the hand takes it");
		rope.MoveHand({ 2, -20, 0 });
		for (int i = 0; i < 120; i++) rope.Step(1.0f / 60.0f, {}, Weight, {});
		Check(LengthOf(rope.Points()) < 5.2f && rope.At(10).y > 1.0f, "and no farther than the rope lets it");
		CableRope other = rope.CutAt(0.25f);
		Check(rope.Grabbed() < 0 && other.Grabbed() == 5, "the hand keeps the part that it holds");
		CableRope small;
		small.Make(CableRope::Hang(a, b, 5.0f, 2), 5.0f);
		Check(!small.CutAt(0.5f).Empty(), "the shortest rope can be cut");
	}

	void Tubes() {
		const auto points = CableRope::Hang({ 0, 3, 0 }, { 4, 3, 0 }, 5.0f, 16);
		const auto vertices = CableTube::Vertices(points, 0.05f, 8, 0.5f);
		const auto indices = CableTube::Indices(points.size(), 8);
		bool in = !indices.empty(), out = true;
		for (uint32_t i : indices) in &= i < vertices.size();
		// Every triangle faces away from the line
		for (size_t t = 0; in && t < indices.size(); t += 3) {
			const Vertex& a = vertices[indices[t]]; const Vertex& b = vertices[indices[t + 1]]; const Vertex& c = vertices[indices[t + 2]];
			const glm::vec3 n = glm::cross(b.Position - a.Position, c.Position - a.Position);
			out &= glm::dot(n, a.Normal + b.Normal + c.Normal) > 0.0f;
		}
		Check(in && out, "a closed tube that faces outwards");
		Check(Near(glm::distance(vertices[0].Position, points[0]), 0.05f, 1e-4f), "with its radius");
		Check(CableTube::Vertices({}, 0.05f, 8, 0.5f).empty() && CableTube::Indices(1, 8).empty(), "nothing of nothing");
	}

	int RunSuite() {
		g_Pass = g_Fail = 0;
		Shapes(); Moves(); Cut(); Hands(); Tubes();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("Cable", RunSuite);
}
