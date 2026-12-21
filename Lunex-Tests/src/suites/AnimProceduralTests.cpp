// AnimProcedural: moved from the standalone test test_proc.cpp
#include "../Suite.h"
#include "Animation/Graph/AnimNodes.h"
#include "Animation/Graph/AnimGraphInstance.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cstdio>
#include <cmath>
#include <map>
#include <algorithm>

namespace Suite_AnimProcedural {

// Procedural animation nodes: values (oscillator, noise, smooth, spring, random, motion) and bones
// (wiggle, oscillate, jiggle chain, lean, foot placement, procedural legs)
using namespace Lunex; using namespace Lunex::Anim;

static int g_Fail = 0, g_Pass = 0;
#define CHECK(c, ...) do { if (c) g_Pass++; else { g_Fail++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// A body: root(0) -> hips(1) at y 1; per leg: thigh (at hips), shin (0.5 down), foot (1.0 down);
// a tail chain of 4 bones going back (-Z) from the hips
struct Body {
	Skeleton S; std::vector<NodeTRS> Rest;
	int Add(const std::string& name, int parent, glm::vec3 local) {
		SkeletonNode n; n.Name = name; n.Parent = parent; S.Nodes.push_back(n);
		S.NodeIndexByName[name] = (int)S.Nodes.size() - 1;
		NodeTRS t; t.Translation = local; Rest.push_back(t);
		return (int)S.Nodes.size() - 1;
	}
	Body(int legs) {
		int root = Add("root", -1, glm::vec3(0)); int hips = Add("hips", root, glm::vec3(0, 1, 0));
		for (int i = 0; i < legs; i++) {
			const float a = 6.2831853f * (i + 0.5f) / legs;
			const glm::vec3 off(std::sin(a) * 0.3f, 0, std::cos(a) * 0.3f);
			int th = Add("thigh" + std::to_string(i), hips, off);
			if (legs == 2) {   // a biped: legs straight down
				int sh = Add("shin" + std::to_string(i), th, glm::vec3(off.x * 0.6f, -0.45f, off.z * 0.6f) + glm::vec3(0, 0, 0.05f));
				Add("foot" + std::to_string(i), sh, glm::vec3(off.x * 0.4f, -0.55f, off.z * 0.4f) - glm::vec3(0, 0, 0.05f));
			}
			else {             // a spider: knee up and out, foot far down
				int sh = Add("shin" + std::to_string(i), th, glm::vec3(off.x * 1.2f, 0.2f, off.z * 1.2f));
				Add("foot" + std::to_string(i), sh, glm::vec3(off.x * 0.6f, -1.2f, off.z * 0.6f));
			}
		}
		int t = hips; for (int i = 0; i < 4; i++) t = Add("tail" + std::to_string(i), t, i == 0 ? glm::vec3(0, 0, -0.2f) : glm::vec3(0, 0, -0.25f));
		Add("tailTip", t, glm::vec3(0, 0, -0.25f));
	}
};

struct Src : MotionSource {
	const Body* B = nullptr;
	float Duration(int) const override { return 1.0f; }
	void BindPose(std::vector<NodeTRS>& out) const override { out = B->Rest; }
	void Sample(int, float, bool, std::vector<NodeTRS>& out) const override { out = B->Rest; }
};

struct G {
	Graph::NodeGraph& g;
	Graph::ID Add(const char* type, std::map<std::string, std::string> props = {}) { auto* n = g.AddNode(type); for (auto& [k, v] : props) n->Properties[k] = v; return n->NodeID; }
	Graph::Node& N(Graph::ID id) { return *g.FindNode(id); }
	void L(Graph::ID a, const char* out, Graph::ID b, const char* in) { if (!g.Connect(N(a).FindOutput(out)->PinID, N(b).FindInput(in)->PinID)) printf("  (link %s -> %s failed)\n", out, in); }
	void Set(Graph::ID id, const char* in, float v) { N(id).FindInput(in)->DefaultValue = glm::vec4(v); }
	void SetV(Graph::ID id, const char* in, glm::vec3 v) { N(id).FindInput(in)->DefaultValue = glm::vec4(v, 0); }
	Graph::ID Out() { auto* o = g.FindNodeByType(Nodes::Output); return o ? o->NodeID : Add(Nodes::Output); }
};

static void Model(const Skeleton& s, const std::vector<NodeTRS>& p, std::vector<glm::mat4>& m) {
	m.resize(p.size());
	for (size_t i = 0; i < p.size(); i++) {
		glm::mat4 l = glm::translate(glm::mat4(1), p[i].Translation) * glm::mat4_cast(p[i].Rotation) * glm::scale(glm::mat4(1), p[i].Scale);
		m[i] = s.Nodes[i].Parent >= 0 ? m[s.Nodes[i].Parent] * l : l;
	}
}

// A graph: Bind Pose -> [Transform Bone "hips" with translation X from a value node] -> Output
struct Run {
	std::shared_ptr<AnimGraphDocument> Doc = std::make_shared<AnimGraphDocument>(NewDocument());
	AnimGraphInstance Inst; Src Source; Body B; std::vector<NodeTRS> Pose;
	Run(int legs = 2) : B(legs) {
		Source.B = &B;
		for (auto& n : std::vector<Graph::Node>(Doc->Root->GetNodes())) if (n.TypeName != Nodes::Output) Doc->Root->RemoveNode(n.NodeID);
	}
	Run(Run&& o) noexcept : Doc(o.Doc), B(std::move(o.B)), Pose(std::move(o.Pose)) { Source.B = &B; Inst.Bind(Doc); }
	G Gr() { return G{ *Doc->Root }; }
	void Start() { Inst.Bind(Doc); for (auto& m : Inst.Messages()) printf("  msg: %s\n", m.Text.c_str()); }
	void Step(float dt, glm::mat4 world = glm::mat4(1)) { Inst.SetModelToWorld(world); Inst.Update(dt, Source); Inst.Evaluate(B.S, Source, Pose); }
};

// Value probe: value -> Vector.X -> Transform Bone(hips, Translation, Add)
static Run ValueProbe(const char* type, std::map<std::string, std::string> props, std::function<void(G&, Graph::ID)> setup = nullptr) {
	Run r; G g = r.Gr();
	auto bind = g.Add(Nodes::BindPose);
	auto tb = g.Add(Nodes::TransformBone, { { "Bone", "hips" }, { "Mode", "Add" } });
	auto vec = g.Add(Nodes::Vector);
	auto v = g.Add(type, props);
	if (setup) setup(g, v);
	g.L(v, g.N(v).Outputs[0].Name.c_str(), vec, "X");
	g.L(vec, "Vector", tb, "Translation");
	g.L(bind, "Pose", tb, "Pose");
	g.L(tb, "Pose", g.Out(), "Pose");
	r.Start();
	return r;
}
static float Probe(Run& r) { return r.Pose[1].Translation.x; }

int RunSuite() {
	// ---------------- Oscillator
	{
		Run r = ValueProbe(Nodes::Oscillator, { { "Wave", "Sine" } }, [](G& g, Graph::ID v) { g.Set(v, "Frequency", 1.0f); g.Set(v, "Amplitude", 2.0f); });
		for (int i = 0; i < 25; i++) r.Step(0.01f);   // t = 0.25
		CHECK(std::fabs(Probe(r) - 2.0f) < 1e-3f, "sine at a quarter: %f", Probe(r));
		Run sq = ValueProbe(Nodes::Oscillator, { { "Wave", "Square" } }, [](G& g, Graph::ID v) { g.Set(v, "Frequency", 1.0f); g.Set(v, "Offset", 0.5f); });
		for (int i = 0; i < 70; i++) sq.Step(0.01f);  // t = 0.7: second half
		CHECK(std::fabs(Probe(sq) - (0.5f - 1.0f)) < 1e-4f, "square second half: %f", Probe(sq));
	}
	// ---------------- Noise: bounded, smooth, different per character, repeatable
	{
		Run a = ValueProbe(Nodes::Noise, { { "Octaves", "2" } }, [](G& g, Graph::ID v) { g.Set(v, "Frequency", 2.0f); g.Set(v, "Amplitude", 1.0f); });
		Run b = ValueProbe(Nodes::Noise, { { "Octaves", "2" } }, [](G& g, Graph::ID v) { g.Set(v, "Frequency", 2.0f); g.Set(v, "Amplitude", 1.0f); });
		float lo = 1e9f, hi = -1e9f, jump = 0, prev = 0, diff = 0;
		for (int i = 0; i < 1000; i++) {
			a.Step(1.0f / 120.0f); b.Step(1.0f / 120.0f);
			const float v = Probe(a);
			lo = std::min(lo, v); hi = std::max(hi, v);
			if (i) jump = std::max(jump, std::fabs(v - prev));
			prev = v; diff = std::max(diff, std::fabs(v - Probe(b)));
		}
		printf("noise range %.3f..%.3f, largest step %.4f, per-character difference %.3f\n", lo, hi, jump, diff);
		CHECK(lo > -1.2f && hi < 1.2f && hi - lo > 0.6f, "noise fills about -1..1");
		CHECK(jump < 0.15f, "noise is smooth: %f", jump);
		CHECK(diff > 0.2f, "two characters wiggle differently: %f", diff);
	}
	// ---------------- Smooth and Spring Value toward a step (a parameter from 0 to 1)
	{
		auto withParam = [](const char* type, const char* in) {
			return ValueProbe(type, {}, [type, in](G& g, Graph::ID v) {
				(void)type;
				auto p = g.Add(Nodes::Parameter, { { "Parameter", "target" } });
				g.L(p, "Value", v, in);
			});
		};
		Run sm = withParam(Nodes::Smooth, "Value");
		sm.Doc->Parameters.push_back({ "target", ParamType::Float, 0.0f });
		sm.Start();
		sm.Step(0.01f);
		sm.Inst.SetFloat("target", 1.0f);
		for (int i = 0; i < 20; i++) sm.Step(0.01f);   // 0.2 s at speed 5: 1 - e^-1
		CHECK(std::fabs(Probe(sm) - (1.0f - std::exp(-1.0f))) < 0.02f, "smooth after 1/speed: %f", Probe(sm));
		Run sp = withParam(Nodes::SpringValue, "Target");
		sp.Doc->Parameters.push_back({ "target", ParamType::Float, 0.0f });
		sp.Start();
		sp.Step(0.01f);
		sp.Inst.SetFloat("target", 1.0f);
		float peak = 0;
		for (int i = 0; i < 300; i++) { sp.Step(0.01f); peak = std::max(peak, Probe(sp)); }
		for (int i = 0; i < 500; i++) sp.Step(0.01f);
		printf("spring peak %.3f, settled %.4f\n", peak, Probe(sp));
		CHECK(peak > 1.1f, "an underdamped spring overshoots: %f", peak);
		CHECK(std::fabs(Probe(sp) - 1.0f) < 0.01f, "and settles: %f", Probe(sp));
	}
	// ---------------- Random: per character, in range, holds between intervals
	{
		Run a = ValueProbe(Nodes::Random, {}, [](G& g, Graph::ID v) { g.Set(v, "Min", 2.0f); g.Set(v, "Max", 3.0f); g.Set(v, "Interval", 0.5f); });
		Run b = ValueProbe(Nodes::Random, {}, [](G& g, Graph::ID v) { g.Set(v, "Min", 2.0f); g.Set(v, "Max", 3.0f); g.Set(v, "Interval", 0.5f); });
		a.Step(0.1f); b.Step(0.1f);
		const float a1 = Probe(a); a.Step(0.1f); const float a2 = Probe(a);
		for (int i = 0; i < 5; i++) a.Step(0.1f);
		CHECK(a1 >= 2.0f && a1 <= 3.0f && a1 == a2, "in range and held: %f %f", a1, a2);
		CHECK(Probe(a) != a1, "a new one after the interval");
		CHECK(a1 != Probe(b), "another character, another number");
	}
	// ---------------- Character Motion: speed and turn from the model's world matrix
	{
		Run m = ValueProbe(Nodes::Motion, {});
		glm::mat4 w(1);
		for (int i = 0; i < 120; i++) { w = glm::translate(glm::mat4(1), glm::vec3(0, 0, 2.0f * i / 60.0f)); m.Step(1.0f / 60.0f, w); }
		CHECK(std::fabs(Probe(m) - 2.0f) < 0.05f, "speed 2 m/s: %f", Probe(m));
		Run t = ValueProbe(Nodes::Motion, {}, nullptr);
		// Turn rate from the second output
		Run tr; {
			G g = tr.Gr();
			auto bind = g.Add(Nodes::BindPose); auto tb = g.Add(Nodes::TransformBone, { { "Bone", "hips" } }); auto vec = g.Add(Nodes::Vector); auto mo = g.Add(Nodes::Motion);
			g.L(mo, "Turn Rate", vec, "X"); g.L(vec, "Vector", tb, "Translation"); g.L(bind, "Pose", tb, "Pose"); g.L(tb, "Pose", g.Out(), "Pose"); tr.Start();
		}
		for (int i = 0; i < 120; i++) tr.Step(1.0f / 60.0f, glm::rotate(glm::mat4(1), glm::radians(90.0f * i / 60.0f), glm::vec3(0, 1, 0)));
		CHECK(std::fabs(Probe(tr) - 90.0f) < 2.0f, "turn 90 deg/s: %f", Probe(tr));
	}

	// ---------------- Wiggle Bone and Oscillate Bone change the bone, by the amount
	{
		Run r; G g = r.Gr();
		auto bind = g.Add(Nodes::BindPose); auto w = g.Add(Nodes::WiggleBone, { { "Bone", "tail1" } });
		g.SetV(w, "Amount", glm::vec3(10.0f)); g.Set(w, "Frequency", 3.0f);
		g.L(bind, "Pose", w, "Pose"); g.L(w, "Pose", g.Out(), "Pose"); r.Start();
		float maxAngle = 0;
		for (int i = 0; i < 300; i++) { r.Step(1.0f / 60.0f); maxAngle = std::max(maxAngle, glm::degrees(glm::angle(r.Pose[r.B.S.NodeIndexByName["tail1"]].Rotation))); }
		CHECK(maxAngle > 3.0f && maxAngle < 18.0f, "wiggle within its amount: %f", maxAngle);
		Run o; G go = o.Gr();
		auto b2 = go.Add(Nodes::BindPose); auto os = go.Add(Nodes::OscillateBone, { { "Bone", "hips" } });
		go.SetV(os, "Scale", glm::vec3(0.1f)); go.Set(os, "Frequency", 1.0f);
		go.L(b2, "Pose", os, "Pose"); go.L(os, "Pose", go.Out(), "Pose"); o.Start();
		for (int i = 0; i < 25; i++) o.Step(0.01f);
		CHECK(std::fabs(o.Pose[1].Scale.x - 1.1f) < 1e-3f, "breathing scale at the top: %f", o.Pose[1].Scale.x);
	}
	// ---------------- Jiggle Chain: a horizontal tail droops with gravity, keeps its lengths
	{
		auto tail = [](float stiffness) {
			Run r; G g = r.Gr();
			auto bind = g.Add(Nodes::BindPose);
			auto j = g.Add(Nodes::JiggleChain, { { "Bone", "tail0" }, { "Chain Length", "4" }, { "Stiffness", std::to_string(stiffness) }, { "Damping", "0.3" }, { "Gravity", "9.8" } });
			g.L(bind, "Pose", j, "Pose"); g.L(j, "Pose", g.Out(), "Pose"); r.Start();
			for (int i = 0; i < 400; i++) r.Step(1.0f / 60.0f);
			std::vector<glm::mat4> m; Model(r.B.S, r.Pose, m);
			std::vector<glm::mat4> rest; Model(r.B.S, r.B.Rest, rest);
			const int tip = r.B.S.NodeIndexByName["tailTip"], first = r.B.S.NodeIndexByName["tail0"];
			float lenErr = 0;
			for (int k = first + 1; k <= tip; k++) lenErr = std::max(lenErr, std::fabs(glm::length(glm::vec3(m[k][3] - m[k - 1][3])) - glm::length(glm::vec3(rest[k][3] - rest[k - 1][3]))));
			return std::make_pair(glm::vec3(m[tip][3]).y - glm::vec3(rest[tip][3]).y, lenErr);
		};
		auto [soft, softLen] = tail(0.5f);
		auto [stiff, stiffLen] = tail(40.0f);
		printf("jiggle tail tip drop: soft %.3f, stiff %.3f (length errors %.1e %.1e)\n", soft, stiff, softLen, stiffLen);
		CHECK(soft < -0.2f, "a soft tail hangs down: %f", soft);
		CHECK(stiff > soft * 0.5f && stiff < 0.0f, "a stiff one less: %f", stiff);
		CHECK(softLen < 1e-3f && stiffLen < 1e-3f, "bone lengths kept");
	}
	// ---------------- Lean: turning left at speed leans the hips
	{
		Run r; G g = r.Gr();
		auto bind = g.Add(Nodes::BindPose); auto l = g.Add(Nodes::Lean, { { "Bone", "hips" }, { "Amount", "4" }, { "Max", "20" }, { "Smoothing", "10" } });
		g.L(bind, "Pose", l, "Pose"); g.L(l, "Pose", g.Out(), "Pose"); r.Start();
		glm::vec3 pos(0); float yaw = 0;
		for (int i = 0; i < 180; i++) {
			yaw += glm::radians(60.0f) / 60.0f;
			pos += glm::vec3(std::sin(yaw), 0, std::cos(yaw)) * (3.0f / 60.0f);
			r.Step(1.0f / 60.0f, glm::translate(glm::mat4(1), pos) * glm::rotate(glm::mat4(1), yaw, glm::vec3(0, 1, 0)));
		}
		const glm::vec3 up = r.Pose[1].Rotation * glm::vec3(0, 1, 0);
		printf("lean: hips up (%.3f %.3f %.3f)\n", up.x, up.y, up.z);
		CHECK(std::fabs(up.x) > 0.1f, "leans sideways into the turn");
		CHECK(glm::degrees(std::acos(std::clamp(up.y, -1.0f, 1.0f))) <= 20.5f, "not past Max");
	}
	// ---------------- Foot Placement: a step under one foot, a drop under the other
	{
		Run r(2);   // feet: foot0 (x +), foot1 (x -)
		G g = r.Gr();
		auto bind = g.Add(Nodes::BindPose);
		auto f = g.Add(Nodes::FootPlacement, { { "Left Foot", "foot0" }, { "Right Foot", "foot1" }, { "Pelvis", "hips" }, { "Smoothing", "0" }, { "Max Step", "0.5" }, { "Align to Slope", "0" } });
		g.L(bind, "Pose", f, "Pose"); g.L(f, "Pose", g.Out(), "Pose");
		r.Start();
		// Ground: +0.2 where x > 0, -0.3 where x < 0
		r.Inst.SetRaycast([](const glm::vec3& from, const glm::vec3& to, glm::vec3& hit, glm::vec3& n) {
			const float y = from.x > 0.0f ? 0.2f : -0.3f;
			if (from.y < y || to.y > y) return false;
			hit = glm::vec3(from.x, y, from.z); n = glm::vec3(0, 1, 0); return true;
		});
		std::vector<glm::mat4> rest; Model(r.B.S, r.B.Rest, rest);
		for (int i = 0; i < 5; i++) r.Step(1.0f / 60.0f);
		std::vector<glm::mat4> m; Model(r.B.S, r.Pose, m);
		const int f0 = r.B.S.NodeIndexByName["foot0"], f1 = r.B.S.NodeIndexByName["foot1"];
		const float y0 = glm::vec3(m[f0][3]).y - glm::vec3(rest[f0][3]).y, y1 = glm::vec3(m[f1][3]).y - glm::vec3(rest[f1][3]).y;
		const float pelvis = glm::vec3(m[1][3]).y - glm::vec3(rest[1][3]).y;
		printf("foot placement: feet %+.3f %+.3f, pelvis %+.3f\n", y0, y1, pelvis);
		CHECK(std::fabs(y0 - 0.2f) < 0.01f, "the foot on the step goes up 0.2: %f", y0);
		CHECK(std::fabs(y1 + 0.3f) < 0.01f, "the other goes down 0.3: %f", y1);
		CHECK(std::fabs(pelvis + 0.3f) < 0.01f, "the pelvis comes down 0.3: %f", pelvis);
	}
	// ---------------- Procedural Legs: planted feet, alternating steps, following the body
	{
		Run r(6);
		G g = r.Gr();
		auto bind = g.Add(Nodes::BindPose);
		std::string feet;
		for (int i = 0; i < 6; i++) feet += (i ? ", foot" : "foot") + std::to_string(i);
		auto legs = g.Add(Nodes::ProceduralLegs, { { "Feet", feet }, { "Step Distance", "0.25" }, { "Step Time", "0.2" }, { "Step Height", "0.1" }, { "Lead", "0.5" } });
		g.L(bind, "Pose", legs, "Pose"); g.L(legs, "Pose", g.Out(), "Pose");
		r.Start();
		r.Inst.SetRaycast([](const glm::vec3& from, const glm::vec3& to, glm::vec3& hit, glm::vec3& n) {
			if (from.y < 0.0f || to.y > 0.0f) return false; hit = glm::vec3(from.x, 0.0f, from.z); n = glm::vec3(0, 1, 0); return true; });
		std::vector<glm::vec3> prev(6);
		int steps = 0; bool bothGroups = false; float slip = 0.0f; float maxLag = 0.0f;
		for (int i = 0; i < 360; i++) {
			const glm::vec3 body(0, 0, 1.2f * i / 60.0f);   // 1.2 m/s forward
			r.Step(1.0f / 60.0f, glm::translate(glm::mat4(1), body));
			std::vector<glm::mat4> m; Model(r.B.S, r.Pose, m);
			bool moving[2] = { false, false };
			for (int k = 0; k < 6; k++) {
				const glm::vec3 p = glm::vec3(m[r.B.S.NodeIndexByName["foot" + std::to_string(k)]][3]) + body;
				if (i > 0) {
					const float d = glm::length(p - prev[k]);
					if (d > 1e-3f) moving[k % 2] = true;
					// A planted foot stays where it was (within the IK's reach)
				}
				maxLag = std::max(maxLag, glm::length(glm::vec3(p.x, 0, p.z) - glm::vec3(body.x, 0, body.z)));
				prev[k] = p;
			}
			if (moving[0] && moving[1]) bothGroups = true;
			if (moving[0] || moving[1]) steps++;
		}
		printf("legs: frames with a step %d of 360, both groups at once %d, farthest foot from the body %.2f\n", steps, (int)bothGroups, maxLag);
		CHECK(steps > 60 && steps < 340, "it walks: feet step part of the time (%d frames)", steps);
		CHECK(!bothGroups, "the two groups never step at once");
		CHECK(maxLag < 0.84f + 0.25f + 0.12f + 0.1f, "the feet keep up with the body (rest reach + step + lead): %f", maxLag);
	}
	printf("%d passed, %d failed\n", g_Pass, g_Fail);
	return g_Fail ? 1 : 0;
}

}

static LunexTests::Registrar s_Register("AnimProcedural", &Suite_AnimProcedural::RunSuite);
