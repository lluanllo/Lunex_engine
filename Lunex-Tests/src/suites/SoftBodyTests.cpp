// Soft bodies: the lattice that stands for a mesh and what moves it (Physics/SoftBody)
#include "../Suite.h"
#include "Physics/SoftBody/SoftBodySolver.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>

namespace Suite_SoftBody {

	using namespace Lunex;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }
	static void Within(float value, float from, float to, const char* what) {
		if (value >= from && value <= to) g_Pass++; else { g_Fail++; printf("FAIL %s: %g is not in %g..%g\n", what, value, from, to); }
	}

	struct Shape { std::vector<glm::vec3> P; std::vector<uint32_t> I; };
	static Shape Box(const glm::vec3& size) {
		Shape s;
		for (int c = 0; c < 8; c++) s.P.push_back((glm::vec3(c & 1, c >> 1 & 1, c >> 2) - 0.5f) * size);
		s.I = { 0,2,1, 1,2,3, 4,5,6, 5,7,6, 0,1,4, 1,5,4, 2,6,3, 3,6,7, 0,4,2, 2,4,6, 1,3,5, 3,7,5 };
		return s;
	}
	static Shape Ball(float radius, int rings = 24, int sides = 32) {
		Shape s;
		for (int r = 0; r <= rings; r++) for (int i = 0; i <= sides; i++) {
			const float a = 3.14159265f * r / rings, b = 6.2831853f * i / sides;
			s.P.push_back(glm::vec3(std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)) * radius);
		}
		for (int r = 0; r < rings; r++) for (int i = 0; i < sides; i++) {
			const uint32_t a = r * (sides + 1) + i, b = a + sides + 1;
			for (uint32_t v : { a, a + 1, b, a + 1, b + 1, b }) s.I.push_back(v);
		}
		return s;
	}
	static std::shared_ptr<const SoftLattice> Lattice(const Shape& s, int resolution) { return std::make_shared<SoftLattice>(s.P, s.I, resolution); }

	struct Floor : SoftCollider {
		glm::vec3 Up{ 0.0f, 1.0f, 0.0f };
		Floor() { Min = glm::vec3(-1e6f); Max = glm::vec3(1e6f, 5.0f, 1e6f); }
		bool Touch(const glm::vec3&, const glm::vec3& now, float thickness, glm::vec3& normal, float& depth) const override {
			normal = Up;
			depth = thickness - glm::dot(now, Up);
			return depth > 0.0f;
		}
	};
	struct Sphere : SoftCollider {
		glm::vec3 Center{ 0.0f };
		float Radius = 0.5f;
		Sphere() { Min = glm::vec3(-1e6f); Max = glm::vec3(1e6f); }
		bool Touch(const glm::vec3&, const glm::vec3& now, float thickness, glm::vec3& normal, float& depth) const override {
			const float d = glm::distance(now, Center);
			if (d < 1e-6f) return false;
			normal = (now - Center) / d;
			depth = Radius + thickness - d;
			return depth > 0.0f;
		}
	};

	static const glm::vec3 kGravity(0.0f, -9.81f, 0.0f);
	static constexpr float kStep = 1.0f / 60.0f;

	static float Lowest(const SoftBody& b) { glm::vec3 lo, hi; b.Bounds(lo, hi); return lo.y; }
	static float Highest(const SoftBody& b) { glm::vec3 lo, hi; b.Bounds(lo, hi); return hi.y; }

	static void Lattices() {
		const auto box = Lattice(Box({ 1.0f, 2.0f, 1.0f }), 8);
		Check(box->Cells.size() == 4 * 8 * 4 && box->Points.size() == 5 * 9 * 5 && box->Tetras.size() == box->Cells.size() * 5, "a box is all its cells");
		Check(box->Closed, "and it is closed");
		Within(box->Volume, 1.99f, 2.01f, "with its volume");
		float share = 0.0f, tetras = 0.0f;
		for (float s : box->Share) share += s;
		for (const SoftTetra& t : box->Tetras) tetras += t.Volume;
		Within(share, 0.999f, 1.001f, "the shares add up to one");
		Within(tetras, 1.99f, 2.01f, "and the tetrahedra to its volume");
		Check(glm::length(box->Center) < 1e-4f, "its center is in the middle");
		// The faces of neighbours are the same triangles: the diagonals meet
		std::map<std::array<uint32_t, 3>, int> faces;
		for (const SoftTetra& t : box->Tetras) for (int skip = 0; skip < 4; skip++) {
			std::array<uint32_t, 3> f{};
			for (int i = 0, k = 0; i < 4; i++) if (i != skip) f[k++] = t.P[i];
			std::sort(f.begin(), f.end());
			faces[f]++;
		}
		const auto alone = std::count_if(faces.begin(), faces.end(), [](const auto& f) { return f.second == 1; });
		Check(alone == 2 * 2 * (4 * 4 + 4 * 8 + 4 * 8), "the tetrahedra fit each other");
		float furthest = 0.0f;
		for (const glm::vec3& p : { glm::vec3(0.5f, 1.0f, 0.5f), glm::vec3(0.1f, -0.7f, 0.33f), glm::vec3(-0.5f, -1.0f, 0.2f) }) {
			const SoftBinding b = box->Bind(p);
			furthest = std::max(furthest, glm::distance(p, SoftLattice::Blend(box->Cells[b.Cell], b.At, [&](uint32_t i) { return box->Points[i]; })));
		}
		Check(furthest < 1e-5f, "a point goes back to where it was bound");
		Within(box->Distance({ 0.0f, 0.0f, 0.0f }), -0.52f, -0.48f, "distance inside");
		Within(box->Distance({ 0.6f, 0.0f, 0.0f }), 0.09f, 0.11f, "distance outside");
		int corners = 0;
		for (const SoftBinding& s : box->Skin) {
			const glm::vec3 p = SoftLattice::Blend(box->Cells[s.Cell], s.At, [&](uint32_t i) { return box->Points[i]; });
			corners += std::abs(std::abs(p.x) - 0.5f) < 1e-4f && std::abs(std::abs(p.y) - 1.0f) < 1e-4f && std::abs(std::abs(p.z) - 0.5f) < 1e-4f;
		}
		Check(corners == 8, "its corners are in the skin");
		Check(box->Skin.size() > 100 && box->Skin.size() < 1500, "which covers it");

		const auto ball = Lattice(Ball(0.5f), 8);
		Check(ball->Closed && ball->Cells.size() < 512, "a ball leaves the corners of its box out");
		Within(ball->Volume, 0.50f, 0.56f, "volume of a ball");
		glm::vec3 slope;
		Within(ball->Distance({ 0.3f, 0.0f, 0.0f }, &slope), -0.23f, -0.17f, "distance in a ball");
		Check(slope.x > 0.8f, "and the way out");

		Shape sheet;
		sheet.P = { { -1, 0, -1 }, { 1, 0, -1 }, { 1, 0, 1 }, { -1, 0, 1 } };
		sheet.I = { 0, 1, 2, 0, 2, 3 };
		const auto open = Lattice(sheet, 6);
		Check(!open->Empty() && !open->Closed, "a sheet has no inside, and still has cells");
		Check(Lattice({}, 6)->Empty() && Lattice({ { glm::vec3(1), glm::vec3(1), glm::vec3(1) }, { 0, 1, 2 } }, 6)->Empty(), "nothing and a single point have none");
		Check(Lattice(Box({ 1, 1, 1 }), 1000)->Cells.size() <= SoftLattice::kMostCells, "never too many");
	}

	static void Free() {
		SoftBody b(Lattice(Box({ 1, 1, 1 }), 4), 10.0f, { 0, 5, 0 }, glm::angleAxis(0.7f, glm::normalize(glm::vec3(1, 2, 3))));
		SoftIsland island;
		island.Members.push_back({ &b });
		const auto start = b.Position;
		for (int i = 0; i < 120; i++) island.Step(glm::vec3(0.0f), kStep);
		float moved = 0.0f;
		for (size_t i = 0; i < start.size(); i++) moved = std::max(moved, glm::distance(start[i], b.Position[i]));
		Within(moved, 0.0f, 3e-3f, "left alone it does not move");
		b.SetVelocity({ 1, 0, 0 }, { 0, 3, 0 });
		for (int i = 0; i < 60; i++) island.Step(glm::vec3(0.0f), kStep);
		Within(b.Center().x, 0.98f, 1.02f, "it flies as far as it should");
		const glm::vec3 v = b.LinearVelocity();
		Within(glm::length(v - glm::vec3(1, 0, 0)), 0.0f, 0.02f, "its speed stays");
		const glm::vec3 across = b.Turn() * glm::vec3(1, 0, 0);
		(void)across;
		float spin = 0.0f, total = 0.0f;
		for (size_t i = 0; i < b.Position.size(); i++) {
			const glm::vec3 r = b.Position[i] - b.Center();
			spin += glm::cross(r, b.Velocity[i] - v).y; total += r.x * r.x + r.z * r.z;
		}
		Within(spin / total, 2.4f, 3.05f, "and its spin too: only its wobble is damped");
		const glm::vec3 before = b.LinearVelocity();
		b.Push(b.Center() + glm::vec3(0, 0.5f, 0), { 0, -20, 0 }, 0.1f);
		Within(b.LinearVelocity().y - before.y, -2.01f, -1.99f, "a push is its impulse over its mass");
		for (int i = 0; i < 60; i++) island.Step(kGravity, kStep);
		Within(b.LinearVelocity().y, -11.95f, -11.6f, "and it falls like anything");
		b.Carry({ 0, 0, 0 }, glm::quat(1, 0, 0, 0), { 100, 0, 0 }, glm::quat(1, 0, 0, 0));
		Within(b.Center().x, 101.0f, 103.5f, "it is carried whole");
		Within(b.Volume(), 0.98f, 1.02f, "with its volume");
	}

	// How much a cube of water weight sinks into itself on the floor
	static float Sag(int resolution, int substeps, float young, float poisson) {
		SoftBody b(Lattice(Box({ 1, 1, 1 }), resolution), 1000.0f, { 0, 0.51f, 0 }, glm::quat(1, 0, 0, 0));
		b.Material.Young = young; b.Material.Poisson = poisson; b.Material.Substeps = substeps; b.Material.Friction = 0.0f; b.Material.Damping = 5.0f;
		Floor floor;
		SoftIsland island;
		island.Rigids.emplace_back();
		island.Members.push_back({ &b, { &floor } });
		for (int i = 0; i < 300; i++) island.Step(kGravity, kStep);
		Within(b.Speed(), 0.0f, 0.02f, "it lies still in the end");
		Within(Lowest(b), -0.01f, 0.02f, "on the floor");
		// What the floor pushes up is what it weighs
		glm::vec3 up(0.0f);
		for (const auto& c : island.Contacts) up += c.Impulse;
		Within(up.y / kStep, 9810.0f * 0.9f, 9810.0f * 1.1f, "the floor holds its weight");
		return 1.01f - Highest(b);
	}

	static void Elastic() {
		// A column under its own weight: density g H^2 / 2E = 4.9 cm
		const float coarse = Sag(3, 10, 100000.0f, 0.3f), fine = Sag(6, 10, 100000.0f, 0.3f), more = Sag(3, 20, 100000.0f, 0.3f);
		printf("  sag: 3 cells %.1f mm, 6 cells %.1f mm, 20 substeps %.1f mm (49 in theory)\n", coarse * 1e3f, fine * 1e3f, more * 1e3f);
		Within(coarse, 0.035f, 0.070f, "it sinks what its stiffness says");
		Within(fine / coarse, 0.7f, 1.6f, "whatever its cells");
		Within(more / coarse, 0.75f, 1.3f, "and its substeps");
		const float soft = Sag(4, 10, 25000.0f, 0.3f), hard = Sag(4, 10, 400000.0f, 0.3f);
		Check(soft > 3.0f * hard, "softer, further");

		SoftBody b(Lattice(Box({ 1, 1, 1 }), 4), 500.0f, { 0, 0.51f, 0 }, glm::quat(1, 0, 0, 0));
		b.Material.Young = 15000.0f; b.Material.Poisson = 0.49f;
		Floor floor;
		SoftIsland island;
		island.Rigids.emplace_back();
		island.Members.push_back({ &b, { &floor } });
		for (int i = 0; i < 240; i++) island.Step(kGravity, kStep);
		glm::vec3 lo, hi;
		b.Bounds(lo, hi);
		Check(hi.x - lo.x > 1.02f, "what it loses in height it gains in width");
		Within(b.Volume(), 0.95f, 1.03f, "and its volume stays");
		b.Material.Inflation = 1.5f;
		for (int i = 0; i < 120; i++) island.Step(kGravity, kStep);
		Within(b.Volume(), 1.4f, 1.56f, "blown up it takes that much more room");
	}

	static void Hard() {
		// Flattened completely, turned inside out, thrown: it always comes back
		SoftBody b(Lattice(Ball(0.5f), 6), 5.0f, { 0, 0, 0 }, glm::quat(1, 0, 0, 0));
		SoftIsland island;
		island.Members.push_back({ &b });
		for (glm::vec3& p : b.Position) p.y = 0.0f;
		for (int i = 0; i < 300; i++) island.Step(glm::vec3(0.0f), kStep);
		Check(!b.Broken(), "flattened: still numbers");
		Within(b.Volume(), 0.9f, 1.1f, "and it has its volume again");
		for (glm::vec3& p : b.Position) p *= 0.05f;
		for (int i = 0; i < 300; i++) island.Step(glm::vec3(0.0f), kStep);
		Within(b.Volume(), 0.9f, 1.1f, "from a crumb too");

		SoftBody fast(Lattice(Ball(0.5f), 6), 5.0f, { 0, 3, 0 }, glm::quat(1, 0, 0, 0));
		fast.SetVelocity({ 0, -60, 0 }, { 0, 0, 0 });
		Floor floor;
		SoftIsland crash;
		crash.Rigids.emplace_back();
		crash.Members.push_back({ &fast, { &floor } });
		float lowest = 1.0f, highest = 0.0f;
		for (int i = 0; i < 240; i++) { crash.Step(kGravity, kStep); lowest = std::min(lowest, fast.Center().y); if (i > 20) highest = std::max(highest, fast.Center().y); }
		Check(!fast.Broken() && lowest > 0.0f, "at 60 m/s it does not go through the floor");
		Check(highest > 1.0f, "and it bounces");

		SoftBody dent(Lattice(Box({ 1, 1, 1 }), 4), 100.0f, { 0, 0.51f, 0 }, glm::quat(1, 0, 0, 0));
		dent.Material.Yield = 0.05f; dent.Material.Young = 30000.0f;
		SoftIsland press;
		press.Rigids.resize(2);
		press.Rigids[1].Position = { 0, 1.5f, 0 };
		press.Rigids[1].Linear = { 0, -0.5f, 0 };
		Sphere ball;
		ball.Rigid = 1;
		press.Members.push_back({ &dent, { &floor, &ball } });
		for (int i = 0; i < 60; i++) { ball.Center = press.Rigids[1].Position; press.Step(kGravity, kStep); }
		press.Members[0].Colliders.pop_back();
		for (int i = 0; i < 240; i++) press.Step(kGravity, kStep);
		float middle = 0.0f;
		for (size_t i = 0; i < dent.Position.size(); i++) if (glm::length(dent.Rest().Points[i] - glm::vec3(0, 0.5f, 0)) < 0.01f) middle = dent.Position[i].y;
		Within(middle, 0.4f, 0.93f, "clay keeps the dent");
	}

	static void WithRigids() {
		// In the air: what one gets the other loses
		SoftBody b(Lattice(Ball(0.5f), 6), 4.0f, { 0, 0, 0 }, glm::quat(1, 0, 0, 0));
		b.SetVelocity({ 5, 0, 0 }, { 0, 0, 0 });
		SoftIsland island;
		island.Rigids.resize(1);
		SoftRigid& r = island.Rigids[0];
		r.Position = { 1.5f, 0.1f, 0 };
		r.InvMass = 0.5f; r.InvInertia = glm::mat3(1.0f / (0.4f * 2.0f * 0.25f));
		Sphere ball;
		island.Members.push_back({ &b, { &ball } });
		for (int i = 0; i < 60; i++) { ball.Center = r.Position; island.Step(glm::vec3(0.0f), kStep); }
		const glm::vec3 momentum = b.LinearVelocity() * 4.0f + r.Linear * 2.0f;
		Within(glm::length(momentum - glm::vec3(20, 0, 0)), 0.0f, 0.4f, "a rigid ball takes what the soft one gives");
		Check(r.Linear.x > 3.0f && b.LinearVelocity().x < 4.0f, "and it goes ahead of it");

		// Resting on top
		SoftBody bed(Lattice(Box({ 2, 1, 2 }), 6), 200.0f, { 0, 0.51f, 0 }, glm::quat(1, 0, 0, 0));
		bed.Material.Young = 20000.0f; bed.Material.Damping = 3.0f;
		Floor floor;
		SoftIsland rest;
		rest.Rigids.resize(2);
		rest.Rigids[1].Position = { 0, 1.8f, 0 };
		rest.Rigids[1].Acceleration = kGravity;
		rest.Rigids[1].InvMass = 1.0f / 30.0f; rest.Rigids[1].InvInertia = glm::mat3(1.0f / (0.4f * 30.0f * 0.25f));
		Sphere weight;
		weight.Rigid = 1;
		rest.Members.push_back({ &bed, { &floor, &weight } });
		float last = 0.0f, shake = 0.0f;
		for (int i = 0; i < 600; i++) { weight.Center = rest.Rigids[1].Position; rest.Step(kGravity, kStep); if (i > 540) shake = std::max(shake, std::abs(rest.Rigids[1].Position.y - last)); last = rest.Rigids[1].Position.y; }
		Within(last, 1.0f, 1.5f, "something heavy sinks into it and stays on top");
		Within(shake, 0.0f, 3e-4f, "without shaking");

		// Friction on a slope of 20 degrees
		for (const bool grips : { true, false }) {
			Floor slope;
			slope.Up = glm::normalize(glm::vec3(std::sin(0.349f), std::cos(0.349f), 0.0f));
			SoftBody on(Lattice(Box({ 1, 0.5f, 1 }), 4), 20.0f, slope.Up * 0.27f, glm::angleAxis(-0.349f, glm::vec3(0, 0, 1)));
			on.Material.Friction = grips ? 0.8f : 0.0f; on.Material.Young = 100000.0f;
			SoftIsland hill;
			hill.Rigids.emplace_back();
			hill.Members.push_back({ &on, { &slope } });
			const glm::vec3 from = on.Center();
			for (int i = 0; i < 120; i++) hill.Step(kGravity, kStep);
			const float slid = glm::distance(on.Center(), from);
			if (grips) Within(slid, 0.0f, 0.08f, "with friction it stays on a slope"); else Within(slid, 5.8f, 7.2f, "without it, it slides like ice");
		}
	}

	static void Together() {
		// One on top of the other
		const auto cube = Lattice(Box({ 1, 1, 1 }), 4);
		SoftBody low(cube, 20.0f, { 0, 0.51f, 0 }, glm::quat(1, 0, 0, 0)), high(cube, 20.0f, { 0.1f, 1.7f, 0 }, glm::quat(1, 0, 0, 0));
		low.Material.Young = high.Material.Young = 30000.0f;
		Floor floor;
		SoftIsland island;
		island.Rigids.emplace_back();
		island.Members.push_back({ &low, { &floor } });
		island.Members.push_back({ &high, { &floor } });
		for (int i = 0; i < 1200; i++) island.Step(kGravity, kStep);   // (let go at once it jumps like a spring)
		Within(high.Center().y - low.Center().y, 0.9f, 1.05f, "two soft cubes stack");
		Within(low.Speed() + high.Speed(), 0.0f, 0.15f, "and hardly sway");
		Check(std::any_of(island.Contacts.begin(), island.Contacts.end(), [](const auto& c) { return !c.Collider && c.Most > 0.0f; }), "and it is known that they touch");

		// Hanging, and carried
		SoftBody jelly(cube, 200.0f, { 0, 0, 0 }, glm::quat(1, 0, 0, 0));
		jelly.Material.Young = 5000.0f;
		for (uint32_t i = 0; i < cube->Points.size(); i++) if (cube->Points[i].y > 0.49f) jelly.Anchors.push_back({ i, -1, jelly.Position[i] });
		SoftIsland hang;
		hang.Members.push_back({ &jelly });
		for (int i = 0; i < 180; i++) hang.Step(kGravity, kStep);
		Within(Highest(jelly), 0.499f, 0.501f, "what is held stays");
		Check(Lowest(jelly) < -0.51f && Lowest(jelly) > -0.8f, "the rest hangs");
		for (int k = 0; k < 60; k++) { for (auto& a : jelly.Anchors) a.At.x += 0.05f; hang.Step(kGravity, kStep); }
		Within(jelly.Center().x, 2.3f, 3.6f, "and it follows");

		// From a rigid body that nothing else holds: both fall together
		SoftBody tied(cube, 10.0f, { 0, 0, 0 }, glm::quat(1, 0, 0, 0));
		SoftIsland fall;
		fall.Rigids.resize(1);
		fall.Rigids[0].Position = { 0, 1, 0 };
		fall.Rigids[0].InvMass = 0.1f; fall.Rigids[0].InvInertia = glm::mat3(0.6f); fall.Rigids[0].Linear = { 4, 0, 0 };
		for (uint32_t i = 0; i < cube->Points.size(); i++) if (cube->Points[i].y > 0.49f) tied.Anchors.push_back({ i, 0, tied.Position[i] });
		fall.Members.push_back({ &tied });
		for (int i = 0; i < 90; i++) {
			// (the caller says where they are at the start of each step)
			fall.Step(glm::vec3(0.0f), kStep);
			for (auto& a : tied.Anchors) a.At = fall.Rigids[0].FromStart(a.At);
		}
		Within(glm::length(tied.LinearVelocity() * 10.0f + fall.Rigids[0].Linear * 10.0f - glm::vec3(40, 0, 0)), 0.0f, 1.0f, "tied to a rigid body they share what they carry");
	}

	static void Cost() {
		for (const int resolution : { 5, 8, 12 }) {
			const auto made = std::chrono::steady_clock::now();
			const auto rest = Lattice(Ball(0.5f), resolution);
			const double making = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - made).count();
			SoftBody b(rest, 5.0f, { 0, 0.52f, 0 }, glm::quat(1, 0, 0, 0));
			Floor floor;
			SoftIsland island;
			island.Rigids.emplace_back();
			island.Members.push_back({ &b, { &floor } });
			const auto start = std::chrono::steady_clock::now();
			for (int i = 0; i < 60; i++) island.Step(kGravity, kStep);
			const double each = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 60.0;
			printf("  ball of %d cells across: %zu cells, %zu skin points, made in %.0f ms, %.2f ms a step\n", resolution, rest->Cells.size(), rest->Skin.size(), making, each);
		}
	}

	// Foam pressed flat, or stood on by far more than it holds, comes back when it is let go
	static void Foam() {
		for (float poisson : { 0.0f, 0.4f }) for (float most : { 0.3f, 0.02f }) {
			SoftBody b(Lattice(Box({ 2.0f, 0.6f, 2.0f }), 8), 60.0f, { 0, 0.32f, 0 }, glm::quat(1, 0, 0, 0));
			b.Material.Young = 12000.0f; b.Material.Poisson = poisson; b.Material.Damping = 8.0f; b.Material.Friction = 0.9f;
			Floor floor;
			SoftIsland island;
			island.Rigids.emplace_back();
			island.Members.push_back({ &b, { &floor } });
			for (int i = 0; i < 60; i++) { for (glm::vec3& p : b.Position) p = glm::vec3(p.x * 0.99f, std::min(p.y, most), p.z * 0.99f); island.Step(kGravity, kStep); }
			for (int i = 0; i < 1200; i++) island.Step(kGravity, kStep);   // (let go at once it jumps like a spring)
			Within(Highest(b) - Lowest(b), 0.5f, 0.7f, "foam comes back from being crushed");
			Within(b.Volume(), 0.85f, 1.1f, "with all its volume");
		}
	}

	// A stiff ball left on a floor stays there: nothing in how it is solved sets it rolling
	static void Rest() {
		SoftBody b(Lattice(Ball(0.5f), 7), 900.0f, { 0, 0.51f, 0 }, glm::quat(1, 0, 0, 0));
		b.Material.Young = 300000.0f; b.Material.Poisson = 0.95f * 0.49f; b.Material.Damping = 1.0f; b.Material.Friction = 1.2f;
		Floor floor;
		SoftIsland island;
		island.Rigids.emplace_back();
		island.Members.push_back({ &b, { &floor } });
		float furthest = 0.0f;
		for (int i = 0; i < 900; i++) { island.Step(kGravity, kStep); furthest = std::max(furthest, glm::length(glm::vec2(b.Center().x, b.Center().z))); }
		Within(furthest, 0.0f, 0.05f, "a ball left on a floor does not start to roll");
		Within(b.Speed(), 0.0f, 0.02f, "and it stops");
	}

	static int Run() {
		Foam();
		Rest();
		Lattices();
		Free();
		Elastic();
		Hard();
		WithRigids();
		Together();
		Cost();
		printf("SoftBody: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("SoftBody", Run);
}
