// AnimGraphExtras: moved from the standalone test test_extras.cpp
#include "../Suite.h"
#include "Animation/Graph/AnimNodes.h"
#include "Animation/Graph/AnimGraphInstance.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cstdio>
#include <cmath>
#include <map>
#include <algorithm>

namespace Suite_AnimGraphExtras {

// Tests of Mirror Pose, Aim Offset, Random Sequence Player, montage sections and blend profiles
using namespace Lunex; using namespace Lunex::Anim;

static int g_Fail = 0, g_Pass = 0;
#define CHECK(c, ...) do { if (c) g_Pass++; else { g_Fail++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static bool Near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) <= e; }
static bool NearV(glm::vec3 a, glm::vec3 b, float e = 1e-3f) { return glm::length(a - b) <= e; }

// Skeleton: root(0) -> hips(1) -> spine(2); hips -> Leg.L(3), Leg.R(4); spine -> LeftArm(5), RightArm(6)
// Rest: symmetric across X; the arms' local axes are NOT mirrored (both like the right one)
static Skeleton MakeSkel() {
	Skeleton s;
	const char* names[] = { "root", "hips", "spine", "Leg.L", "Leg.R", "LeftArm", "RightArm" };
	const int parents[] = { -1, 0, 1, 1, 1, 2, 2 };
	s.Nodes.resize(7);
	for (int i = 0; i < 7; i++) { s.Nodes[i].Name = names[i]; s.Nodes[i].Parent = parents[i]; s.NodeIndexByName[names[i]] = i; }
	return s;
}
static std::vector<NodeTRS> Rest() {
	std::vector<NodeTRS> p(7);
	p[1].Translation = { 0, 1, 0 };
	p[2].Translation = { 0, 0.5f, 0 };
	p[3].Translation = { 0.2f, 0, 0 };  p[3].Rotation = glm::angleAxis(3.14159f, glm::vec3(0, 0, 1));
	p[4].Translation = { -0.2f, 0, 0 }; p[4].Rotation = glm::angleAxis(3.14159f, glm::vec3(0, 0, 1));
	p[5].Translation = { 0.3f, 0.2f, 0 }; p[5].Rotation = glm::angleAxis(-1.5708f, glm::vec3(0, 0, 1));   // points +X
	p[6].Translation = { -0.3f, 0.2f, 0 }; p[6].Rotation = glm::angleAxis(1.5708f, glm::vec3(0, 0, 1));   // points -X
	return p;
}

// Clips: "pose" bends LeftArm forward and Leg.R back; "aim_*" turn the spine; numbered clips mark node 0
struct Src : MotionSource {
	std::vector<std::string> Names; std::map<std::string, float> Len;
	float Duration(int slot) const override { if (slot < 0 || slot >= int(Names.size())) return 0; auto it = Len.find(Names[slot]); return it != Len.end() ? it->second : 1.0f; }
	void BindPose(std::vector<NodeTRS>& out) const override { out = Rest(); }
	void Sample(int slot, float t, bool loop, std::vector<NodeTRS>& out) const override {
		out = Rest();
		if (slot < 0) return;
		const std::string& n = Names[slot];
		if (n == "pose") {
			out[5].Rotation = glm::normalize(glm::angleAxis(0.6f, glm::vec3(1, 0, 0)) * out[5].Rotation);
			out[4].Rotation = glm::normalize(out[4].Rotation * glm::angleAxis(0.4f, glm::vec3(1, 0, 0)));
			out[1].Translation += glm::vec3(0.1f, 0, 0.05f);
			out[2].Rotation = glm::angleAxis(0.3f, glm::vec3(0, 1, 0));
		}
		else if (n == "turned") out[1].Rotation = glm::angleAxis(3.0f, glm::vec3(0, 1, 0));
		else if (n.rfind("aim_", 0) == 0) {
			float yaw = 0, pitch = 0;
			if (n == "aim_l") yaw = 0.8f; if (n == "aim_r") yaw = -0.8f; if (n == "aim_u") pitch = 0.5f; if (n == "aim_d") pitch = -0.5f;
			out[2].Rotation = glm::angleAxis(yaw, glm::vec3(0, 1, 0)) * glm::angleAxis(pitch, glm::vec3(1, 0, 0));
		}
		else out[0].Translation = glm::vec3(float(std::atoi(n.c_str() + 1)) * 100.0f + t, 0, 0);   // "c3"
	}
	void Sync(const std::vector<std::string>& names) { for (size_t i = Names.size(); i < names.size(); i++) Names.push_back(names[i]); }
};

struct G {
	Graph::NodeGraph& g;
	Graph::ID Add(const char* type, std::map<std::string, std::string> props = {}) { auto* n = g.AddNode(type); for (auto& [k, v] : props) n->Properties[k] = v; return n->NodeID; }
	Graph::Node& N(Graph::ID id) { return *g.FindNode(id); }
	void L(Graph::ID a, const char* out, Graph::ID b, const char* in) { if (!g.Connect(N(a).FindOutput(out)->PinID, N(b).FindInput(in)->PinID)) printf("  (link %s -> %s failed)\n", out, in); }
	void Set(Graph::ID id, const char* in, float v) { N(id).FindInput(in)->DefaultValue = glm::vec4(v); }
	Graph::ID Out() { auto* o = g.FindNodeByType(Nodes::Output); return o ? o->NodeID : Add(Nodes::Output); }
};

static void Model(const Skeleton& s, const std::vector<NodeTRS>& p, std::vector<glm::mat4>& m) {
	m.resize(p.size());
	for (size_t i = 0; i < p.size(); i++) {
		glm::mat4 l = glm::translate(glm::mat4(1), p[i].Translation) * glm::mat4_cast(p[i].Rotation) * glm::scale(glm::mat4(1), p[i].Scale);
		m[i] = s.Nodes[i].Parent >= 0 ? m[s.Nodes[i].Parent] * l : l;
	}
}
static glm::vec3 Flip(glm::vec3 v) { v.x = -v.x; return v; }

int RunSuite() {
	Skeleton sk = MakeSkel();
	sk.GlobalInverse = glm::mat4(1.0f);
	std::vector<NodeTRS> pose;

	// ================================================================== Additive with a turned root
	for (const bool turned : { false, true }) {
		auto d = std::make_shared<AnimGraphDocument>(NewDocument());
		G g{ *d->Root };
		for (auto& n : std::vector<Graph::Node>(g.g.GetNodes())) if (n.TypeName != Nodes::Output) g.g.RemoveNode(n.NodeID);
		auto base = g.Add(Nodes::BindPose);
		auto clip = g.Add(Nodes::Clip, { { "Clip", turned ? "turned" : "pose" } });
		auto add = g.Add(Nodes::ApplyAdditive);
		g.L(base, "Pose", add, "Base"); g.L(clip, "Pose", add, "Additive"); g.L(add, "Pose", g.Out(), "Pose");
		AnimGraphInstance inst; inst.Bind(d);
		Skeleton bones = sk;
		for (int i = 1; i < 7; i++) bones.Nodes[i].BoneIndex = i - 1;
		Src src; src.Sync(inst.ClipNames());
		for (int frame = 0; frame < 3; frame++) { inst.Update(0.1f, src); inst.Evaluate(bones, src, pose); }
		CHECK(inst.Messages().size() == (turned ? 1u : 0u), "an additive clip with its root turned is told once: %d messages", int(inst.Messages().size()));
	}

	// ================================================================== Mirror Pose
	{
		auto d = std::make_shared<AnimGraphDocument>(NewDocument());
		d->Parameters.push_back({ "m", ParamType::Float, 1.0f });
		G g{ *d->Root };
		for (auto& n : std::vector<Graph::Node>(g.g.GetNodes())) if (n.TypeName != Nodes::Output) g.g.RemoveNode(n.NodeID);
		auto clip = g.Add(Nodes::Clip, { { "Clip", "pose" } });
		auto mir = g.Add(Nodes::Mirror, { { "Axis", "X" }, { "Plane", "Model" } });
		auto par = g.Add(Nodes::Parameter, { { "Parameter", "m" }, { "Type", "Float" } });
		g.L(clip, "Pose", mir, "Pose"); g.L(par, "Value", mir, "Alpha"); g.L(mir, "Pose", g.Out(), "Pose");
		AnimGraphInstance inst; inst.Bind(d);
		for (auto& m : inst.Messages()) printf("  msg: %s\n", m.Text.c_str());
		CHECK(inst.Messages().empty(), "mirror graph compiles");
		Src src; src.Sync(inst.ClipNames());
		inst.Update(0.0f, src); inst.Evaluate(sk, src, pose);
		std::vector<NodeTRS> orig; src.Sample(0, 0, true, orig);
		std::vector<glm::mat4> mo, mm, mr; Model(sk, orig, mo); Model(sk, pose, mm); Model(sk, Rest(), mr);
		// Every bone's head lands on the reflection of its partner's
		const int partner[] = { 0, 1, 2, 4, 3, 6, 5 };
		bool heads = true;
		for (int i = 0; i < 7; i++) if (!NearV(glm::vec3(mm[i][3]), Flip(glm::vec3(mo[partner[i]][3])))) { heads = false; printf("  head %d: %.3f %.3f %.3f\n", i, mm[i][3].x, mm[i][3].y, mm[i][3].z); }
		CHECK(heads, "mirrored heads are the reflection of the partners'");
		// Where each bone points (its Y axis, the tail): reflection of the partner's
		bool tails = true;
		for (int i = 0; i < 7; i++) {
			const glm::vec3 a = glm::vec3(mm[i] * glm::vec4(0, 1, 0, 0));
			const glm::vec3 b = Flip(glm::vec3(mo[partner[i]] * glm::vec4(0, 1, 0, 0)));
			if (!NearV(a, b)) { tails = false; printf("  tail %d: %.3f %.3f %.3f vs %.3f %.3f %.3f\n", i, a.x, a.y, a.z, b.x, b.y, b.z); }
		}
		CHECK(tails, "mirrored bone directions are the reflection of the partners'");
		// Mirror twice = the original
		{
			auto d2 = std::make_shared<AnimGraphDocument>(*d);
			G h{ *d2->Root };
			auto mir2 = h.Add(Nodes::Mirror, { { "Plane", "Model" } });
			Graph::ID out = h.Out();
			for (auto& l : std::vector<Graph::Link>(h.g.GetLinks())) if (l.ToPin == h.N(out).FindInput("Pose")->PinID) h.g.RemoveLink(l.LinkID);
			Graph::ID first = 0; for (auto& n : h.g.GetNodes()) if (n.TypeName == Nodes::Mirror && n.NodeID != mir2) first = n.NodeID;
			h.L(first, "Pose", mir2, "Pose"); h.L(mir2, "Pose", out, "Pose");
			AnimGraphInstance i2; i2.Bind(d2);
			Src s2; s2.Sync(i2.ClipNames());
			std::vector<NodeTRS> p2; i2.Update(0, s2); i2.Evaluate(sk, s2, p2);
			bool same = p2.size() == orig.size();
			for (size_t i = 0; same && i < orig.size(); i++) same = NearV(p2[i].Translation, orig[i].Translation) && std::abs(glm::dot(p2[i].Rotation, orig[i].Rotation)) > 0.9999f;
			CHECK(same, "mirror of the mirror is the original");
		}
		// Rest pose mirrored = rest pose (symmetric rig, unmirrored local axes)
		{
			auto d3 = std::make_shared<AnimGraphDocument>(NewDocument());
			G h{ *d3->Root };
			for (auto& n : std::vector<Graph::Node>(h.g.GetNodes())) if (n.TypeName != Nodes::Output) h.g.RemoveNode(n.NodeID);
			auto b = h.Add(Nodes::BindPose); auto m3 = h.Add(Nodes::Mirror, { { "Plane", "Model" } });
			h.L(b, "Pose", m3, "Pose"); h.L(m3, "Pose", h.Out(), "Pose");
			AnimGraphInstance i3; i3.Bind(d3); Src s3; std::vector<NodeTRS> p3; i3.Update(0, s3); i3.Evaluate(sk, s3, p3);
			auto r = Rest(); bool same = true;
			for (size_t i = 0; i < r.size(); i++) same &= NearV(p3[i].Translation, r[i].Translation) && std::abs(glm::dot(p3[i].Rotation, r[i].Rotation)) > 0.9999f;
			CHECK(same, "rest pose mirrors onto itself");
		}
		// A model away from its origin (Dancer.fbx sits 2 m off): the plane goes through its middle
		{
			Skeleton off = sk; off.GlobalInverse = glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 0, 0));
			AnimGraphInstance i4; i4.Bind(d); Src s4; s4.Sync(i4.ClipNames());
			std::vector<NodeTRS> p4; i4.Update(0, s4); i4.Evaluate(off, s4, p4);
			std::vector<glm::mat4> a4, b4; std::vector<NodeTRS> o4; s4.Sample(0, 0, true, o4);
			auto modelOff = [&](const std::vector<NodeTRS>& p, std::vector<glm::mat4>& m) { Model(sk, p, m); for (auto& x : m) x = off.GlobalInverse * x; };
			modelOff(o4, a4); modelOff(p4, b4);
			bool ok = true;
			for (int i = 0; i < 7; i++) { glm::vec3 w = glm::vec3(a4[partner[i]][3]); w.x = 6.0f - w.x; ok &= NearV(glm::vec3(b4[i][3]), w); }
			CHECK(ok, "an off-center model mirrors across its own middle");
		}
		// Plane Character: through the hips of the pose (the "pose" clip moves them 0.1 to +X)
		{
			auto d5 = std::make_shared<AnimGraphDocument>(*d);
			for (auto& n : d5->Root->GetNodes()) if (n.TypeName == Nodes::Mirror) const_cast<Graph::Node&>(n).Properties["Plane"] = "Character";
			AnimGraphInstance i5; i5.Bind(d5); Src s5; s5.Sync(i5.ClipNames());
			std::vector<NodeTRS> p5; i5.Update(0, s5); i5.Evaluate(sk, s5, p5);
			std::vector<glm::mat4> m5; Model(sk, p5, m5);
			bool ok = NearV(glm::vec3(m5[1][3]), glm::vec3(mo[1][3]));
			for (int i = 0; i < 7; i++) { glm::vec3 w = glm::vec3(mo[partner[i]][3]); w.x = 0.2f - w.x; ok &= NearV(glm::vec3(m5[i][3]), w); }
			CHECK(ok, "Plane Character: the hips stay, the rest mirrors around them");
		}
		// Alpha 0: untouched
		inst.SetFloat("m", 0.0f); inst.Update(0, src); inst.Evaluate(sk, src, pose);
		bool untouched = true; for (size_t i = 0; i < pose.size(); i++) untouched &= NearV(pose[i].Translation, orig[i].Translation);
		CHECK(untouched, "alpha 0 leaves the pose");
	}

	// ================================================================== Aim Offset
	{
		auto d = std::make_shared<AnimGraphDocument>(NewDocument());
		d->Parameters.push_back({ "yaw", ParamType::Float, 0 }); d->Parameters.push_back({ "pitch", ParamType::Float, 0 });
		G g{ *d->Root };
		for (auto& n : std::vector<Graph::Node>(g.g.GetNodes())) if (n.TypeName != Nodes::Output) g.g.RemoveNode(n.NodeID);
		auto base = g.Add(Nodes::Clip, { { "Clip", "pose" } });
		auto ao = g.Add(Nodes::AimOffset, {});
		g.N(ao).Properties["Samples"] = FormatSamples({ { "aim_c", { 0, 0 }, 1 }, { "aim_l", { 1, 0 }, 1 }, { "aim_r", { -1, 0 }, 1 }, { "aim_u", { 0, 1 }, 1 }, { "aim_d", { 0, -1 }, 1 } });
		auto py = g.Add(Nodes::Parameter, { { "Parameter", "yaw" }, { "Type", "Float" } });
		auto pp = g.Add(Nodes::Parameter, { { "Parameter", "pitch" }, { "Type", "Float" } });
		g.L(base, "Pose", ao, "Pose"); g.L(py, "Value", ao, "Yaw"); g.L(pp, "Value", ao, "Pitch"); g.L(ao, "Pose", g.Out(), "Pose");
		AnimGraphInstance inst; inst.Bind(d);
		for (auto& m : inst.Messages()) printf("  msg: %s\n", m.Text.c_str());
		CHECK(inst.Messages().empty(), "aim offset compiles");
		Src src; src.Sync(inst.ClipNames());
		std::vector<NodeTRS> b; src.Sample(0, 0, false, b);
		inst.Update(0, src); inst.Evaluate(sk, src, pose);
		CHECK(std::abs(glm::dot(pose[2].Rotation, b[2].Rotation)) > 0.9999f, "at the center the base pose stays");
		inst.SetFloat("yaw", 1.0f); inst.Update(0, src); inst.Evaluate(sk, src, pose);
		const glm::quat want = glm::normalize(b[2].Rotation * glm::angleAxis(0.8f, glm::vec3(0, 1, 0)));
		CHECK(std::abs(glm::dot(pose[2].Rotation, want)) > 0.9999f, "full yaw adds the aim pose's turn");
		CHECK(NearV(pose[1].Translation, b[1].Translation), "other bones keep the base");
		inst.SetFloat("yaw", 0.5f); inst.Update(0, src); inst.Evaluate(sk, src, pose);
		const float ang = 2.0f * std::acos(std::min(1.0f, std::abs(glm::dot(pose[2].Rotation, b[2].Rotation))));
		CHECK(Near(ang, 0.4f, 0.02f), "half yaw adds half the turn (%f)", ang);
	}

	// ================================================================== Random Sequence Player
	{
		auto make = [](std::string extra, uint32_t seed, const char* blend = "0") {
			auto d = std::make_shared<AnimGraphDocument>(NewDocument());
			G g{ *d->Root };
			for (auto& n : std::vector<Graph::Node>(g.g.GetNodes())) if (n.TypeName != Nodes::Output) g.g.RemoveNode(n.NodeID);
			auto r = g.Add(Nodes::RandomPlayer, { { "Seed", std::to_string(seed) }, { "Blend Time", blend }, { "Event", "next" } });
			g.N(r).Properties["Clips"] = FormatSamples({ { "c1", { 1, 0 }, 1 }, { "c2", { 1, 0 }, 1 }, { "c3", { 2, 0 }, 1 } });
			if (extra == "shuffle") g.N(r).Properties["Shuffle"] = "1";
			g.L(r, "Pose", g.Out(), "Pose");
			return d;
		};
		auto play = [&](std::shared_ptr<AnimGraphDocument> d, std::vector<int>& order, int& events, bool& blended) {
			AnimGraphInstance inst; inst.Bind(d); Src src; src.Sync(inst.ClipNames());
			src.Len = { { "c1", 1.0f }, { "c2", 1.5f }, { "c3", 0.8f } };
			int last = -1; events = 0; blended = false;
			for (int f = 0; f < 60 * 60; f++) {
				inst.Update(1.0f / 60.0f, src); inst.Evaluate(sk, src, pose);
				for (auto& e : inst.Events()) if (e == "next") events++;
				const int clip = int(std::floor(pose[0].Translation.x / 100.0f + 0.5f));
				const float frac = pose[0].Translation.x - std::round(pose[0].Translation.x / 100.0f) * 100.0f;
				if (std::abs(frac) > 5.0f) blended = true;   // between two clips' marks: a crossfade
				if (clip != last && std::abs(frac) < 2.0f) { order.push_back(clip); last = clip; }
			}
		};
		std::vector<int> a, b, c; int ea, eb, ec; bool ba, bb, bc;
		play(make("", 7), a, ea, ba); play(make("", 7), b, eb, bb); play(make("", 8), c, ec, bc);
		CHECK(a == b && a.size() > 30, "same seed, same order (%zu clips)", a.size());
		CHECK(a != c, "another seed, another order");
		bool repeat = false; for (size_t i = 1; i < a.size(); i++) repeat |= a[i] == a[i - 1];
		CHECK(!repeat, "Avoid Repeat: never the same clip twice in a row");
		int n3 = int(std::count(a.begin(), a.end(), 3)), n1 = int(std::count(a.begin(), a.end(), 1));
		CHECK(n3 > n1, "weight 2 plays more often (c3 %d, c1 %d)", n3, n1);
		{ std::vector<int> x; int ex; bool bx; play(make("", 7, "0.2"), x, ex, bx); CHECK(bx, "with Blend Time it crossfades between clips"); CHECK(!ba, "without, it cuts"); }
		CHECK(ea == int(a.size()) - 1, "an event per change (%d events, %zu clips)", ea, a.size());
		std::vector<int> s; int es; bool bs; play(make("shuffle", 3), s, es, bs);
		bool rounds = true;
		for (size_t i = 0; i + 3 <= s.size(); i += 3) { std::vector<int> r(s.begin() + i, s.begin() + i + 3); std::sort(r.begin(), r.end()); rounds &= r == std::vector<int>{ 1, 2, 3 }; }
		CHECK(rounds, "Shuffle: every clip once per round");
	}

	// ================================================================== montage sections
	{
		auto d = std::make_shared<AnimGraphDocument>(NewDocument());
		G g{ *d->Root };
		for (auto& n : std::vector<Graph::Node>(g.g.GetNodes())) if (n.TypeName != Nodes::Output) g.g.RemoveNode(n.NodeID);
		auto base = g.Add(Nodes::Clip, { { "Clip", "c0" } });
		auto slot = g.Add(Nodes::Slot, { { "Slot", "DefaultSlot" } });
		g.L(base, "Pose", slot, "Source"); g.L(slot, "Pose", g.Out(), "Pose");
		AnimGraphInstance inst; inst.Bind(d); Src src; src.Sync(inst.ClipNames());
		src.Len["c5"] = 3.0f;
		MontageSettings m; m.BlendIn = 0.0f; m.BlendOut = 0.1f;
		m.Sections = "Start@0; Loop@1>Loop; End@2>";
		inst.PlayMontage("c5", m); src.Sync(inst.ClipNames());
		std::vector<std::string> seen; float maxT = 0;
		for (int f = 0; f < 60 * 4; f++) {
			inst.Update(1.0f / 60.0f, src);
			const std::string s = inst.CurrentSection();
			if (seen.empty() || seen.back() != s) seen.push_back(s);
			maxT = std::max(maxT, inst.MontagePosition());
		}
		CHECK(seen.size() >= 2 && seen[0] == "Start" && seen[1] == "Loop", "Start then Loop (%s %s)", seen.size() > 0 ? seen[0].c_str() : "-", seen.size() > 1 ? seen[1].c_str() : "-");
		CHECK(seen.back() == "Loop" && maxT < 2.0f + 1e-3f && inst.IsMontagePlaying(), "Loop loops on itself (max time %.3f)", maxT);
		CHECK(inst.SetNextSection("Loop", "End"), "relink Loop -> End");
		bool sawEnd = false, ended = false;
		for (int f = 0; f < 60 * 3; f++) {
			inst.Update(1.0f / 60.0f, src);
			if (inst.CurrentSection() == "End") sawEnd = true;
			for (auto& e : inst.Events()) if (e == "MontageEnded") ended = true;
		}
		CHECK(sawEnd && ended && !inst.IsMontagePlaying(), "after Loop comes End, then the montage ends");
		// Jump while playing; ">" in the middle ends there; start section
		MontageSettings m2 = m; m2.Sections = "A@0>; B@1; C@2"; m2.StartSection = "B";
		inst.PlayMontage("c5", m2);
		inst.Update(0.0f, src);
		CHECK(inst.CurrentSection() == "B" && Near(inst.MontagePosition(), 1.0f), "starts at section B (%s %.3f)", inst.CurrentSection().c_str(), inst.MontagePosition());
		for (int f = 0; f < 70; f++) inst.Update(1.0f / 60.0f, src);
		CHECK(inst.CurrentSection() == "C", "B goes on into C");
		CHECK(inst.JumpToSection("A"), "jump to A");
		bool endedA = false; float maxA = 0;
		for (int f = 0; f < 120; f++) { inst.Update(1.0f / 60.0f, src); if (inst.IsMontagePlaying()) maxA = std::max(maxA, inst.MontagePosition()); for (auto& e : inst.Events()) if (e == "MontageEnded") endedA = true; }
		CHECK(endedA && maxA <= 1.0f + 1e-3f, "A ends the montage at its end (%.3f)", maxA);
		// Sections and the pose: the montage's clip time shows in node 0
		MontageSettings m3 = m; m3.Sections = "S@0>T; M@1; T@2>";
		inst.PlayMontage("c5", m3);
		for (int f = 0; f < 66; f++) inst.Update(1.0f / 60.0f, src);
		inst.Evaluate(sk, src, pose);
		CHECK(Near(pose[0].Translation.x, 500.0f + 2.1f, 0.03f), "S jumps to T: clip time %.3f", pose[0].Translation.x - 500.0f);
	}

	// ================================================================== blend profiles
	{
		auto build = [](const char* profile) {
			auto d = std::make_shared<AnimGraphDocument>(NewDocument());
			d->Parameters.push_back({ "go", ParamType::Bool, 0 });
			G g{ *d->Root };
			auto* smNode = g.g.FindNodeByType(Nodes::StateMachine);
			G m{ *smNode->Subgraph };
			for (auto& n : std::vector<Graph::Node>(m.g.GetNodes())) if (n.TypeName == Nodes::State) m.g.RemoveNode(n.NodeID);
			auto entry = m.g.FindNodeByType(Nodes::Entry)->NodeID;
			auto a = m.Add(Nodes::State); m.N(a).Title = "A";
			auto b = m.Add(Nodes::State); m.N(b).Title = "B";
			G sa{ *m.N(a).Subgraph }, sb{ *m.N(b).Subgraph };
			sa.L(sa.Add(Nodes::Clip, { { "Clip", "aim_c" } }), "Pose", sa.Out(), "Pose");
			sb.L(sb.Add(Nodes::Clip, { { "Clip", "pose" } }), "Pose", sb.Out(), "Pose");
			m.L(entry, "Start", a, "In");
			auto t = m.Add(Nodes::Transition, { { "Duration", "1" }, { "Curve", "Linear" }, { "Blend Profile", profile } });
			auto p = m.Add(Nodes::Parameter, { { "Parameter", "go" }, { "Type", "Bool" } });
			m.L(a, "Out", t, "From"); m.L(t, "To", b, "In"); m.L(p, "Is Set", t, "Condition");
			return d;
		};
		auto d = build("spine=0.5, Leg.R=2");
		AnimGraphInstance inst; inst.Bind(d);
		for (auto& msg : inst.Messages()) printf("  msg: %s\n", msg.Text.c_str());
		CHECK(inst.Messages().empty(), "profile graph compiles");
		Src src; src.Sync(inst.ClipNames());
		std::vector<NodeTRS> pa, pb; src.Sample(0, 0, true, pa);
		inst.Update(0.0f, src); src.Sync(inst.ClipNames());
		int slotB = -1; for (size_t i = 0; i < src.Names.size(); i++) if (src.Names[i] == "pose") slotB = int(i);
		src.Sample(slotB, 0, true, pb);
		inst.SetBool("go", true);
		inst.Update(0.0f, src);   // takes the transition
		for (int f = 0; f < 30; f++) inst.Update(1.0f / 60.0f, src);   // 0.5 s
		inst.Evaluate(sk, src, pose);
		auto frac = [&](int n) {   // how far node n's rotation went from A to B
			const float total = std::acos(std::min(1.0f, std::abs(glm::dot(pa[n].Rotation, pb[n].Rotation))));
			const float done = std::acos(std::min(1.0f, std::abs(glm::dot(pa[n].Rotation, pose[n].Rotation))));
			return total > 1e-5f ? done / total : -1.0f;
		};
		CHECK(Near(frac(2), 1.0f, 0.02f), "spine (x0.5) is done at half the time: %.3f", frac(2));
		CHECK(Near(frac(4), 0.25f, 0.03f), "Leg.R (x2) is a quarter in: %.3f", frac(4));
		CHECK(Near(frac(5), 1.0f, 0.02f), "LeftArm under spine follows it: %.3f", frac(5));
		CHECK(inst.InTransition(), "the transition lasts until the slowest bone ends");
		for (int f = 0; f < 60 * 2; f++) inst.Update(1.0f / 60.0f, src);
		CHECK(!inst.InTransition(), "and then it ends");
		inst.Evaluate(sk, src, pose);
		CHECK(Near(frac(4), 1.0f, 0.01f), "Leg.R reached B");
		auto bad = build("spine");
		AnimGraphInstance i2; i2.Bind(bad);
		CHECK(!i2.Messages().empty(), "a profile entry without =multiple is reported");
	}

	printf("%d passed, %d failed\n", g_Pass, g_Fail);
	return g_Fail ? 1 : 0;
}

}

static LunexTests::Registrar s_Register("AnimGraphExtras", &Suite_AnimGraphExtras::RunSuite);
