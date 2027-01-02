#include "../Suite.h"
#include "stpch.h"

#include "Simulation/SimAsset.h"
#include "Simulation/SimGraph.h"

#include <glm/gtc/matrix_transform.hpp>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

// Simulation graphs: shapes as distances, and what the graph gives along time

namespace {

	using namespace Lunex;
	using namespace Lunex::Sim;
	int s_Passed = 0, s_Failed = 0;
	void Check(bool ok, const std::string& what) {
		if (ok) { s_Passed++; return; }
		s_Failed++;
		std::printf("  FAIL %s\n", what.c_str());
	}
	bool Near(float a, float b, float by = 1e-3f) { return std::abs(a - b) < by; }

	void Shapes() {
		Shape ball = Shape::Of(ShapeOp::Sphere, glm::vec3(1.0f));
		Check(Near(Distance(ball.Ops, { 3, 0, 0 }), 2.0f) && Near(Distance(ball.Ops, glm::vec3(0.0f)), -1.0f), "a ball");
		const Shape box = Shape::Of(ShapeOp::Box, { 1, 2, 3 }, 0.2f);
		Check(Near(Distance(box.Ops, { 2, 0, 0 }), 1.0f) && Distance(box.Ops, { 0.99f, 1.99f, 2.99f }) > 0.0f, "a box with round edges");
		Check(Near(Distance(Shape::Of(ShapeOp::Torus, { 2, 0.5f, 2 }).Ops, { 2, 0, 0 }), -0.5f), "a ring");
		Check(Near(Distance(Shape::Of(ShapeOp::Capsule, { 0.5f, 2, 0.5f }).Ops, { 0, 3, 0 }), 1.0f), "a capsule");
		const Shape cone = Shape::Of(ShapeOp::Cone, { 1, 1, 1 });
		Check(std::abs(Distance(cone.Ops, { 0, 1, 0 })) < 1e-3f && Distance(cone.Ops, { 0.9f, 0.5f, 0 }) > 0.0f && Distance(cone.Ops, { 0.8f, -0.9f, 0 }) < 0.0f, "a cone, its tip up");

		Shape moved = ball;
		moved.Move(glm::translate(glm::mat4(1.0f), glm::vec3(5, 0, 0)) * glm::scale(glm::mat4(1.0f), glm::vec3(2.0f)));
		Check(Near(Distance(moved.Ops, { 9, 0, 0 }), 2.0f) && Near(moved.Max.x, 7.0f), "moved and twice as large, in meters");
		Shape row = ball;
		Shape other = ball;
		other.Move(glm::translate(glm::mat4(1.0f), glm::vec3(3, 0, 0)));
		row.Combine(other, ShapeOp::Join, 0.0f);
		Check(row.Ops.size() == 2 && Near(Distance(row.Ops, { 3, 0, 0 }), -1.0f) && Near(Distance(row.Ops, { 1.5f, 0, 0 }), 0.5f), "two joined take two steps");
		Shape cut = ball;
		cut.Combine(other, ShapeOp::Cut, 0.0f);
		Shape half = ball;
		Shape right = Shape::Of(ShapeOp::Box, glm::vec3(1.0f));
		right.Move(glm::translate(glm::mat4(1.0f), glm::vec3(1, 0, 0)));
		half.Combine(right, ShapeOp::Overlap, 0.0f);
		Check(Distance(half.Ops, { -0.5f, 0, 0 }) > 0.0f && Distance(half.Ops, { 0.5f, 0, 0 }) < 0.0f && half.Min.x >= 0.0f, "what both have");
		Shape hole = ball;
		hole.Combine(right, ShapeOp::Cut, 0.0f);
		Check(Distance(hole.Ops, { -0.5f, 0, 0 }) < 0.0f && Distance(hole.Ops, { 0.5f, 0, 0 }) > 0.0f, "one out of the other");
		Shape both = hole;   // (what is made of several steps joined to another: the stack)
		both.Combine(half, ShapeOp::Join, 0.0f);
		Check(Distance(both.Ops, { -0.5f, 0, 0 }) < 0.0f && Distance(both.Ops, { 0.5f, 0, 0 }) < 0.0f, "the two halves together");
		Shape skin = ball;
		skin.Shell(0.2f);
		Check(Near(Distance(skin.Ops, glm::vec3(0.0f)), 0.9f) && Near(Distance(skin.Ops, { 1, 0, 0 }), -0.1f), "only its skin");
		Shape torn = ball;
		torn.BreakUp(0.5f, 0.3f, 1.0f, 0.0f, 0.5f);
		float least = 1.0f, most = -1.0f;
		for (int i = 0; i < 400; i++) {
			const float a = i * 2.39996f, y = 1.0f - 2.0f * (i + 0.5f) / 400.0f, r = std::sqrt(1.0f - y * y);
			const float d = Distance(torn.Ops, { r * std::cos(a), y, r * std::sin(a) });
			least = std::min(least, d); most = std::max(most, d);
		}
		Check(least >= -0.251f && most <= 0.251f && most - least > 0.2f, "noise takes away here and adds there, half of its amount at most");
	}

	void Times() {
		Check(!IsOn(0.5f, 1, 0, 0) && IsOn(5, 1, 0, 0) && IsOn(1.05f, 1, 0.1f, 0) && !IsOn(1.2f, 1, 0.1f, 0) && IsOn(3.05f, 1, 0.1f, 2), "when it is on");
		Check(StartsBetween(0, 0.01f, 0, 0) && !StartsBetween(0.01f, 0.02f, 0, 0) && StartsBetween(0.9f, 1.1f, 1, 0) && StartsBetween(2.9f, 3.1f, 1, 2) && !StartsBetween(2.0f, 2.5f, 1, 2), "when it starts");
	}

	void Graphs() {
		for (const Preset& preset : Presets()) {
			Graph::NodeGraph graph(&Registry());
			Check(BuildPreset(graph, preset.Name), std::string("made: ") + preset.Name);
			const auto begun = std::chrono::steady_clock::now();
			size_t most = 0, feeds = 0;
			bool inside = true, clean = true, fast = true;
			for (int i = 0; i < 120; i++) {
				const Result r = Evaluate(graph, { i / 30.0f, {} });
				clean = clean && r.What && r.Errors.empty();
				if (!r.What) break;
				size_t ops = 0;
				for (const Emitter& e : r.What->Emitters) {
					if (!e.Feeds) continue;
					feeds++;
					ops += e.Where->Ops.size();
					const glm::vec3 middle = (e.Where->Min + e.Where->Max) * 0.5f;
					if (i < 15) inside = inside && std::abs(middle.x) <= r.What->Size.x * 0.5f && middle.y >= -0.1f && middle.y <= r.What->Size.y && std::abs(middle.z) <= r.What->Size.z * 0.5f;
					for (const ShapeOp& op : e.Where->Ops) fast = fast && std::isfinite(op.Extra.x) && op.ToShape == op.ToShape;
				}
				most = std::max(most, ops);
			}
			const float us = std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - begun).count() / 120.0f;
			std::printf("  %-14s %2zu nodes, up to %2zu steps of shape, %.0f us each time\n", preset.Name, graph.GetNodes().size(), most, us);
			Check(clean && feeds > 0 && inside && fast && most <= 96, std::string("it gives something: ") + preset.Name + (clean ? "" : " (errors)") + (inside ? "" : " (out of the box)") + (fast ? "" : " (not a number)"));
		}
		// What is changed on an entity, and how fast a shape goes
		Graph::NodeGraph missile(&Registry());
		BuildPreset(missile, "Missile Trail");
		const auto speedOf = [&](float speed) { const Result r = Evaluate(missile, { 0.5f, { { "Speed", glm::vec4(speed) } } }); return r.What ? r.What->Emitters[0].Where->Ops[0].Extra.x : 0.0f; };
		Check(Near(speedOf(7.0f), 7.0f, 0.1f) && Near(speedOf(20.0f), 20.0f, 0.2f), "a parameter changes how fast it goes, and the shape knows it");
		// A blast: feeds for an instant, its front opens and goes away
		Graph::NodeGraph blast(&Registry());
		BuildPreset(blast, "Explosion");
		const Result a = Evaluate(blast, { 0.03f, {} }), b = Evaluate(blast, { 0.12f, {} }), c = Evaluate(blast, { 3.0f, {} });
		Check(a.What->Emitters[0].Feeds && !b.What->Emitters[0].Feeds && a.What->Shocks.size() == 1 && b.What->Shocks[0].Radius > a.What->Shocks[0].Radius && c.What->Shocks.empty() && a.What->Pushes.size() == 1, "a blast and its front");
		// Written and read: the same
		Graph::NodeGraph empty(&Registry());
		Check(!Evaluate(empty, {}).What, "an empty graph gives nothing");
		Graph::Node* alone = empty.AddNode("Sim.Output");
		Check(alone && !Evaluate(empty, {}).What && Evaluate(empty, {}).Errors.size() == 1, "and says why");
	}

	int Run() {
		s_Passed = s_Failed = 0;
		Shapes();
		Times();
		Graphs();
		std::printf("Simulation: %d passed, %d failed\n", s_Passed, s_Failed);
		return s_Failed;
	}

	static LunexTests::Registrar s_Registrar("Simulation", Run);

}
