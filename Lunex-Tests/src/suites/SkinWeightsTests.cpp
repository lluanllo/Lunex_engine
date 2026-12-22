// SkinWeights: moved from the standalone test test_skin.cpp
#include "../Suite.h"
#include "Animation/Skin/SkinWeights.h"
#include "Animation/Skin/AutoWeights.h"
#include <cstdio>
#include <cmath>
#include <chrono>

namespace Suite_SkinWeights {

using namespace Lunex::Anim;
static int pass = 0, fail = 0;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// Open tube along x from x0 to x1, radius r, centered at (y, z)
static void Tube(std::vector<glm::vec3>& p, std::vector<uint32_t>& idx, float x0, float x1, float r, float y, float z, int rings, int seg, bool caps = true) {
	const uint32_t base = (uint32_t)p.size();
	for (int i = 0; i <= rings; i++) for (int k = 0; k < seg; k++) {
		const float a = 6.2831853f * k / seg;
		p.push_back({ x0 + (x1 - x0) * i / rings, y + r * std::cos(a), z + r * std::sin(a) });
	}
	for (int i = 0; i < rings; i++) for (int k = 0; k < seg; k++) {
		uint32_t a = base + i * seg + k, b = base + i * seg + (k + 1) % seg, c = a + seg, d = b + seg;
		idx.insert(idx.end(), { a, c, b, b, c, d });
	}
	if (caps) for (int e = 0; e < 2; e++) {
		const uint32_t center = (uint32_t)p.size();
		p.push_back({ e ? x1 : x0, y, z });
		const uint32_t ring = base + (e ? rings * seg : 0);
		for (int k = 0; k < seg; k++) idx.insert(idx.end(), { center, ring + k, ring + (k + 1) % seg });
	}
}

int RunSuite() {
	// ---------------- data model
	{
		SkinWeights w;
		w.AddGroup("Hips"); w.AddGroup("Arm.L"); w.AddGroup("Arm.R");
		CHECK(w.AddGroup("Hips") == 0, "dup group");
		w.Meshes.resize(1); w.Meshes[0].resize(3);
		w.Set(0, 0, 0, 0.5f); w.Set(0, 0, 1, 0.3f); w.Set(0, 0, 2, 0.2f);
		CHECK(std::abs(w.Get(0, 0, 1) - 0.3f) < 1e-6f, "get");
		w.Set(0, 0, 1, 0.0f);
		CHECK(w.Meshes[0][0].size() == 2, "set 0 removes");
		w.Normalize(0, 0);
		CHECK(std::abs(w.Get(0, 0, 0) - 0.5f / 0.7f) < 1e-5f, "normalize %f", w.Get(0, 0, 0));
		// Paint 0.9 on group 2 with group 0 locked at 0.5: 2 cannot pass 0.5
		w.Set(0, 1, 0, 0.5f); w.Set(0, 1, 1, 0.5f); w.Set(0, 1, 2, 0.9f);
		std::vector<bool> locked = { true, false, false };
		w.Normalize(0, 1, &locked, 2);
		CHECK(std::abs(w.Get(0, 1, 0) - 0.5f) < 1e-6f && std::abs(w.Get(0, 1, 2) - 0.5f) < 1e-6f && w.Get(0, 1, 1) == 0.0f,
			"locked normalize %f %f %f", w.Get(0, 1, 0), w.Get(0, 1, 1), w.Get(0, 1, 2));
		// Paint 0.3 on group 1 with group 2 at 0.6 and 0 at 0.4: keep 0.3, others share 0.7
		w.Set(0, 2, 0, 0.4f); w.Set(0, 2, 2, 0.6f); w.Set(0, 2, 1, 0.3f);
		w.Normalize(0, 2, nullptr, 1);
		CHECK(std::abs(w.Get(0, 2, 1) - 0.3f) < 1e-6f && std::abs(w.Get(0, 2, 0) - 0.28f) < 1e-5f && std::abs(w.Get(0, 2, 2) - 0.42f) < 1e-5f, "keep normalize");
		// Remove group shifts
		w.RemoveGroup(1);
		CHECK(w.Groups.size() == 2 && w.Groups[1] == "Arm.R" && std::abs(w.Get(0, 2, 1) - 0.42f) < 1e-5f, "remove group");
		// Encode / decode
		const std::string text = w.EncodeWeights();
		SkinWeights r; r.Groups = w.Groups;
		CHECK(r.DecodeWeights(text), "decode");
		bool same = r.Meshes.size() == 1 && r.Meshes[0].size() == 3;
		for (size_t v = 0; same && v < 3; v++) for (int g = 0; g < 2; g++) same &= std::abs(r.Get(0, v, g) - w.Get(0, v, g)) <= 1.0f / 65535.0f;
		CHECK(same, "roundtrip");
		CHECK(!r.DecodeWeights("@@@"), "bad text");
		SkinWeights fewer; fewer.Groups = { "Hips" };
		CHECK(!fewer.DecodeWeights(text), "group out of range rejected");
	}
	// ---------------- clean, limit, pack
	{
		SkinWeights w;
		for (int g = 0; g < 10; g++) w.AddGroup("B" + std::to_string(g));
		w.Meshes.resize(1); w.Meshes[0].resize(1);
		for (int g = 0; g < 10; g++) w.Set(0, 0, g, 0.01f * (g + 1));
		std::vector<int> toBone = { 0, 1, 2, 3, 4, 5, 6, 7, 8, -1 };   // group 9 has no bone
		int ids[8]; float ws[8];
		PackInfluences(w.Meshes[0][0], toBone, ids, ws);
		float sum = 0; for (float x : ws) sum += x;
		CHECK(std::abs(sum - 1.0f) < 1e-5f, "pack sum %f", sum);
		CHECK(ids[0] == 8 && ids[7] == 1, "pack picks largest with bones: %d %d", ids[0], ids[7]);
		// Two groups on one bone add up
		std::vector<int> merge = { 0, 0, 1, 1, 1, 1, 1, 1, 1, 1 };
		PackInfluences(w.Meshes[0][0], merge, ids, ws);
		CHECK(ids[0] == 1 && std::abs(ws[0] - 52.0f / 55.0f) < 1e-5f && ids[1] == 0, "pack merge %d %f", ids[0], ws[0]);
		VertexWeights none;
		PackInfluences(none, toBone, ids, ws);
		CHECK(ws[0] == 0.0f, "unweighted packs zero");
		CHECK(w.LimitTotal(4) == 6 && w.Meshes[0][0].size() == 4 && w.Get(0, 0, 9) > 0.0f, "limit total");
		CHECK(w.Clean(0.085f) == 2, "clean");
	}
	// ---------------- mirror
	{
		std::vector<glm::vec3> p = { { -1, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { -2, 3, 1 }, { 2.0005f, 3, 1 } };
		auto m = BuildMirrorMap(p, 0, 0.001f);
		CHECK(m[0] == 1 && m[1] == 0 && m[2] == 2 && m[3] == 4 && m[4] == 3, "mirror map %d %d %d %d %d", m[0], m[1], m[2], m[3], m[4]);
		SkinWeights w;
		w.AddGroup("mixamorig:LeftArm"); w.AddGroup("Spine");
		w.Meshes = { std::vector<VertexWeights>(5) };
		w.Set(0, 0, 0, 0.75f); w.Set(0, 0, 1, 0.25f);
		std::vector<std::vector<uint8_t>> sel = { { 0, 1, 0, 0, 0 } };
		w.Mirror({ m }, true, &sel);
		const int right = w.FindGroup("mixamorig:RightArm");
		CHECK(right >= 0 && std::abs(w.Get(0, 1, right) - 0.75f) < 1e-6f && std::abs(w.Get(0, 1, 1) - 0.25f) < 1e-6f, "mirror weights");
		CHECK(std::abs(w.Get(0, 0, 0) - 0.75f) < 1e-6f, "unselected side unchanged");
	}
	// ---------------- automatic weights: a two-bone tube (an arm)
	{
		std::vector<glm::vec3> p; std::vector<uint32_t> idx;
		Tube(p, idx, 0.0f, 2.0f, 0.15f, 0, 0, 40, 16);
		std::vector<BoneSegment> bones = { { "Upper", { 0, 0, 0 }, { 1, 0, 0 } }, { "Lower", { 1, 0, 0 }, { 2, 0, 0 } } };
		AutoWeightReport rep;
		SkinWeights w = ComputeAutomaticWeights({ { &p, &idx } }, bones, {}, &rep);
		printf("tube: %zu points %zu tris, %d iterations, %.3f s, %zu unreached\n", rep.Vertices, rep.Triangles, rep.MaxIterationsUsed, rep.Seconds, rep.Unreached);
		bool sums = true, ends = true, monotonic = true;
		float prev = 2.0f;
		for (size_t v = 0; v < p.size(); v++) {
			float s = 0; for (auto& i : w.Meshes[0][v]) s += i.Weight;
			sums &= std::abs(s - 1.0f) < 1e-4f;
			if (p[v].x < 0.4f) ends &= w.Get(0, v, 0) > 0.99f;
			if (p[v].x > 1.6f) ends &= w.Get(0, v, 1) > 0.99f;
		}
		// Along the top line (k = 0): weight of Upper goes down
		for (int i = 0; i <= 40; i++) { float u = w.Get(0, i * 16, 0); monotonic &= u <= prev + 1e-4f; prev = u; }
		const float mid = w.Get(0, 20 * 16, 0);
		CHECK(sums, "tube sums to 1");
		CHECK(ends, "tube ends rigid");
		CHECK(monotonic, "tube monotonic");
		CHECK(mid > 0.3f && mid < 0.7f, "tube elbow blends: %f", mid);
		printf("  upper weight along the tube:");
		for (int i = 0; i <= 40; i += 4) printf(" %.2f", w.Get(0, i * 16, 0));
		printf("\n");
		// Split in two submeshes along the seam: same weights at the welded seam
		std::vector<glm::vec3> pa, pb; std::vector<uint32_t> ia, ib;
		Tube(pa, ia, 0.0f, 1.0f, 0.15f, 0, 0, 20, 16, false);
		Tube(pb, ib, 1.0f, 2.0f, 0.15f, 0, 0, 20, 16, false);
		SkinWeights s2 = ComputeAutomaticWeights({ { &pa, &ia }, { &pb, &ib } }, bones);
		float seam = 0; for (int k = 0; k < 16; k++) seam = std::max(seam, std::abs(s2.Get(0, 20 * 16 + k, 0) - s2.Get(1, k, 0)));
		CHECK(seam < 1e-6f, "seam welded: %f", seam);
		CHECK(std::abs(s2.Get(0, 20 * 16, 0) - 0.5f) < 0.15f, "seam blend %f", s2.Get(0, 20 * 16, 0));

		// Modes
		AutoWeightOptions o; o.Mode = AutoWeightMode::Nearest;
		SkinWeights n = ComputeAutomaticWeights({ { &p, &idx } }, bones, o);
		bool rigid = true; for (auto& v : n.Meshes[0]) rigid &= v.size() == 1 && v[0].Weight == 1.0f;
		CHECK(rigid, "nearest is rigid");
		o.Mode = AutoWeightMode::Distance;
		SkinWeights d = ComputeAutomaticWeights({ { &p, &idx } }, bones, o);
		CHECK(std::abs(d.Get(0, 20 * 16, 0) - 0.5f) < 0.1f && d.Get(0, 0, 0) > 0.99f, "distance blends at the joint %f", d.Get(0, 20 * 16, 0));
	}
	// ---------------- visibility: a thin tube next to a wide one
	{
		std::vector<glm::vec3> p; std::vector<uint32_t> idx;
		Tube(p, idx, 0.0f, 2.0f, 0.3f, 0.0f, 0.0f, 20, 24);
		const size_t wide = p.size();
		Tube(p, idx, 0.0f, 2.0f, 0.05f, 0.45f, 0.0f, 20, 12);
		std::vector<BoneSegment> bones = { { "Wide", { 0, 0, 0 }, { 2, 0, 0 } }, { "Thin", { 0, 0.45f, 0 }, { 2, 0.45f, 0 } } };
		SkinWeights seen = ComputeAutomaticWeights({ { &p, &idx } }, bones);
		AutoWeightOptions blind; blind.Visibility = false;
		SkinWeights noVis = ComputeAutomaticWeights({ { &p, &idx } }, bones, blind);
		// Line of the wide tube facing the thin one (k = 0: y = 0.3)
		float thinSeen = 0, thinBlind = 0;
		for (int i = 0; i <= 20; i++) { thinSeen = std::max(thinSeen, seen.Get(0, i * 24, 1)); thinBlind = std::max(thinBlind, noVis.Get(0, i * 24, 1)); }
		CHECK(thinSeen == 0.0f, "visibility keeps the thin bone off the wide tube: %f", thinSeen);
		CHECK(thinBlind < 0.05f, "without visibility, the facing alone keeps it off too: %f", thinBlind);
		bool thinOwn = true; for (size_t v = wide; v < p.size(); v++) thinOwn &= seen.Get(0, v, 1) > 0.99f;
		CHECK(thinOwn, "thin tube to its own bone");
	}
	// ---------------- a hand resting just above a thigh (A-pose): the thigh keeps the thigh
	{
		std::vector<glm::vec3> p; std::vector<uint32_t> idx;
		Tube(p, idx, 0.0f, 2.0f, 0.3f, 0.0f, 0.0f, 40, 24);           // the "thigh", along x
		const size_t thigh = p.size();
		// The "hand": a short thick tube along z, 2 cm above the thigh (its bone nearer to some thigh points than the thigh's)
		std::vector<glm::vec3> q; std::vector<uint32_t> qi;
		Tube(q, qi, -0.25f, 0.25f, 0.2f, 0.0f, 0.0f, 10, 16);
		for (auto& v : q) v = glm::vec3(1.0f + v.y, 0.52f + v.z, v.x);
		for (auto& i : qi) i += (uint32_t)p.size();
		p.insert(p.end(), q.begin(), q.end()); idx.insert(idx.end(), qi.begin(), qi.end());
		std::vector<BoneSegment> bones = { { "Thigh", { 0, 0, 0 }, { 2, 0, 0 } }, { "Hand", { 1, 0.52f, -0.25f }, { 1, 0.52f, 0.25f } } };
		AutoWeightReport rep;
		SkinWeights w = ComputeAutomaticWeights({ { &p, &idx } }, bones, {}, &rep);
		float handOnThigh = 0.0f;
		for (size_t v = 0; v < thigh; v++) handOnThigh = std::max(handOnThigh, w.Get(0, v, 1));
		printf("overlap: %zu points saw no bone, worst hand weight on the thigh %.3f\n", rep.Unreached, handOnThigh);
		CHECK(handOnThigh < 0.05f, "thigh points under the hand keep the thigh: %f", handOnThigh);
		float thighOnHand = 0.0f;
		for (size_t v = thigh; v < p.size(); v++) thighOnHand = std::max(thighOnHand, w.Get(0, v, 0));
		CHECK(thighOnHand < 0.05f, "the hand keeps the hand: %f", thighOnHand);
	}
	// ---------------- size: a long tube with 24 bones
	{
		std::vector<glm::vec3> p; std::vector<uint32_t> idx;
		Tube(p, idx, 0.0f, 24.0f, 0.4f, 0, 0, 600, 48);
		std::vector<BoneSegment> bones;
		for (int b = 0; b < 24; b++) bones.push_back({ "B" + std::to_string(b), { (float)b, 0, 0 }, { (float)b + 1, 0, 0 } });
		AutoWeightReport rep;
		SkinWeights w = ComputeAutomaticWeights({ { &p, &idx } }, bones, {}, &rep);
		printf("big: %zu points, %zu tris, %d iterations, %.2f s, max %d influences\n", rep.Vertices, rep.Triangles, rep.MaxIterationsUsed, rep.Seconds, w.MaxInfluences());
		CHECK(rep.Seconds < 20.0, "big tube in reasonable time");
		const std::string text = w.EncodeWeights();
		printf("  encoded %zu chars for %zu influences\n", text.size(), w.InfluenceCount());
	}
	printf("%d passed, %d failed\n", pass, fail);
	return fail ? 1 : 0;
}

}

static LunexTests::Registrar s_Register("SkinWeights", &Suite_SkinWeights::RunSuite);
