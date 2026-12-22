// Metarigs: moved from the standalone test test_rigs.cpp
#include "../Suite.h"
#include "Animation/Rig/Metarig.h"
#include "Animation/Rig/BoneNames.h"
#include "Animation/Retarget/Humanoid.h"
#include <cstdio>
#include <set>
#include <random>

namespace Suite_Metarigs {

// Metarig templates: valid hierarchies, symmetric, fitted; roll aims the Z axis
using namespace Lunex::Anim;
static int pass = 0, fail = 0;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
int RunSuite() {
	for (const auto& name : MetarigNames()) {
		auto bones = MakeMetarig(name);
		std::set<std::string> names; int roots = 0;
		bool parents = true, symmetric = true, lengths = true;
		for (auto& b : bones) {
			names.insert(b.Name);
			if (b.Parent.empty()) roots++; else parents &= FindBone(bones, b.Parent) >= 0;
			lengths &= glm::length(b.Tail - b.Head) > 1e-3f;
			const std::string o = MirrorBoneName(b.Name);
			if (o != b.Name) {
				const int i = FindBone(bones, o);
				const glm::vec3 m(-1, 1, 1);
				symmetric &= i >= 0 && glm::length(bones[i].Head - b.Head * m) < 1e-5f && glm::length(bones[i].Tail - b.Tail * m) < 1e-5f;
				if (o != b.Name && b.Name.size() > 2 && b.Name.substr(b.Name.size() - 2) == ".L") symmetric &= b.Tail.x + b.Head.x >= -1e-5f;
			}
		}
		const glm::vec3 lo(-3, 1, -5), hi(3, 5, 5);
		FitToBounds(bones, lo, hi);
		glm::vec3 a(1e9f), z(-1e9f); for (auto& b : bones) { a = glm::min(a, glm::min(b.Head, b.Tail)); z = glm::max(z, glm::max(b.Head, b.Tail)); }
		auto sk = BuildSkeleton(bones);
		printf("%-20s %2zu bones, body %d, fitted size %.2f %.2f %.2f\n", name.c_str(), bones.size(), (int)DetectHumanoid(*sk).IsBody(), z.x - a.x, z.y - a.y, z.z - a.z);
		CHECK(names.size() == bones.size() && roots == 1 && parents, "%s: hierarchy", name.c_str());
		CHECK(symmetric, "%s: symmetric", name.c_str());
		CHECK(lengths, "%s: bone lengths", name.c_str());
		CHECK(std::abs(a.y - 1) < 1e-4f && sk->Nodes.size() == bones.size(), "%s: stands on the floor of the box", name.c_str());
		CHECK(DetectHumanoid(*sk).IsBody() == (name.rfind("Human", 0) == 0), "%s: humanoid only when human", name.c_str());
	}
	std::mt19937 g(1); std::uniform_real_distribution<float> u(-1, 1); float worst = 0;
	for (int i = 0; i < 1000; i++) {
		ArmatureBone b; b.Head = { u(g), u(g), u(g) }; b.Tail = b.Head + glm::vec3(u(g), u(g), u(g)); b.Roll = u(g);
		const glm::vec3 d = glm::normalize(glm::vec3(u(g), u(g), u(g))), y = glm::normalize(b.Tail - b.Head);
		const glm::vec3 want = d - y * glm::dot(d, y); if (glm::length(want) < 0.05f) continue;
		b.Roll = RollToward(b, d);
		worst = std::max(worst, 1.0f - glm::dot(glm::vec3(BoneRest(b)[2]), glm::normalize(want)));
	}
	CHECK(worst < 1e-5f, "roll aims Z: %g", worst);
	printf("%d passed, %d failed\n", pass, fail);
	return fail != 0;
}

}

static LunexTests::Registrar s_Register("Metarigs", &Suite_Metarigs::RunSuite);
