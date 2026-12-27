// A thread of water along a curve: ground, falls, speed, and its tap
#include "../Suite.h"
#include "Physics/Water/SpillShape.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Suite_Spill {

using namespace Lunex;
static int pass = 0, fail = 0;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void Quad(std::vector<glm::vec3>& out, float x0, float x1, float z0, float z1, float y0, float y1) {   // y0 at z0, facing up
	const glm::vec3 a(x0, y0, z0), b(x1, y0, z0), c(x1, y1, z1), d(x0, y1, z1);
	for (const glm::vec3& p : { a, d, c, a, c, b }) out.push_back(p);
}

int RunSuite() {
	// A table 1 m high that ends at z = -2, and the floor: the curve goes along it, over its edge and down
	std::vector<glm::vec3> ground;
	Quad(ground, -5, 5, -2, 5, 1, 1);
	Quad(ground, -5, 5, -10, 5, 0, 0);
	const std::vector<glm::vec3> line = { { 0, 1.1f, 0 }, { 0, 1.1f, -2 }, { 0, 0.9f, -2.3f }, { 0, 0.0f, -2.6f }, { 0, 0.05f, -5 } };
	std::vector<glm::vec3> fine;
	for (size_t i = 0; i + 1 < line.size(); i++) for (int k = 0; k < 20; k++) fine.push_back(glm::mix(line[i], line[i + 1], k / 20.0f));
	fine.push_back(line.back());
	const float width = 0.6f, thick = 0.05f, speed = 0.8f;
	const WaterShape sheet = SpillShape::Sheet(fine, width, thick);
	const auto depths = sheet.Depths(ground, SpillShape::Reach(thick) * 2.0f);
	const SpillShape s = SpillShape::Make(sheet, depths, width, thick, speed);
	CHECK(!s.Empty() && s.Columns() >= 2, "made");
	float freest = 0.0f, fastest = 0.0f, before = -1.0f;
	bool forward = true, onTable = true, onFloor = true;
	for (int i = 0; i < static_cast<int>(s.Rows().size()); i++) {
		const auto& r = s.Rows()[i];
		forward &= r.Time > before; before = r.Time;
		freest = std::max(freest, r.Free); fastest = std::max(fastest, r.Speed);
		const float top = r.Center.y + s.Between(i, 0.0f).y;
		if (r.Center.z > -1.6f) onTable &= r.Free < 0.05f && std::abs(top - 1.0f - r.Thick) < 0.02f;   // (the curve was 10 cm over it)
		if (r.Center.z < -3.2f) onFloor &= r.Free < 0.05f && top < 0.08f && top > -0.02f;
	}
	CHECK(forward, "the water takes its time to every line");
	CHECK(onTable && onFloor, "it lies on the ground that is there: table %d floor %d", onTable, onFloor);
	CHECK(freest > 0.95f, "it falls at the edge: %g", freest);
	CHECK(fastest > 3.0f && fastest < 4.8f, "a fall of a metre: %g m/s", fastest);
	CHECK(s.Rows().back().Thick < 0.01f, "it ends in the ground: %g", s.Rows().back().Thick);
	const auto& falling = *std::max_element(s.Rows().begin(), s.Rows().end(), [](const auto& a, const auto& b) { return a.Speed < b.Speed; });
	CHECK(falling.Thick < thick * 0.6f && falling.Half < width * 0.5f, "thinner where it is fast");
	printf("%zu lines, %.1f m, %.1f s, fastest %.1f m/s\n", s.Rows().size(), s.Length(), s.Seconds(), fastest);

	// In the air all the way: as the curve says
	const SpillShape air = SpillShape::Make(sheet, sheet.Depths({}, SpillShape::Reach(thick) * 2.0f), width, thick, speed);
	CHECK(air.Rows().front().Free > 0.99f && std::abs(air.Between(0, 0.0f).y - thick * 0.5f) < 1e-4f && std::abs(air.Between(0, 0.0f).x + thick * 0.5f) < 1e-4f, "round in the air");
	CHECK(SpillShape::Make(SpillShape::Sheet({ { 0, 0, 0 } }, 1, 1), {}, 1, 1, 1).Empty(), "a point is no curve");

	// ---- Its tap ----
	WaterTap tap;
	tap.Reset(false);
	CHECK(tap.At(5.0, 0.1f) == 0.0f && !tap.IsOpen(), "closed");
	tap.Set(true, 10.0, 100.0); tap.Set(true, 11.0, 100.0);
	tap.Set(false, 12.0, 100.0);
	CHECK(!tap.IsOpen() && tap.At(9.0, 0.1f) == 0.0f && tap.At(11.0, 0.1f) == 1.0f && tap.At(13.0, 0.1f) == 0.0f, "two seconds of water");
	CHECK(tap.At(10.02, 0.1f) > 0.0f && tap.At(10.02, 0.1f) < 1.0f, "its front grows");
	for (int i = 0; i < 50; i++) tap.Set(i % 2 == 0, 20.0 + i, 5.0);
	CHECK(!tap.IsOpen() && tap.At(68.5, 0.1f) == 1.0f && tap.At(67.5, 0.1f) == 0.0f, "what is old is forgotten, not what matters");
	printf("%d passed, %d failed\n", pass, fail);
	return fail != 0;
}

static LunexTests::Registrar s_Registrar("Spill", RunSuite);
}
