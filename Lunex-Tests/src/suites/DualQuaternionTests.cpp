// DualQuaternion: moved from the standalone test test_dq.cpp
#include "../Suite.h"
#include "Animation/Skin/DualQuat.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdio>
#include <random>

namespace Suite_DualQuaternion {

using namespace Lunex::Anim;
static int pass = 0, fail = 0;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
int RunSuite() {
	std::mt19937 g(5); std::uniform_real_distribution<float> u(-1, 1);
	auto rnd = [&](bool scale) {
		glm::mat4 m = glm::translate(glm::mat4(1), glm::vec3(u(g), u(g), u(g)) * 3.0f) * glm::mat4_cast(glm::normalize(glm::quat(u(g), u(g), u(g), u(g))));
		return scale ? m * glm::scale(glm::mat4(1), glm::vec3(1.2f + u(g), 1.2f + u(g), 1.2f + u(g))) : m; };
	// One influence, or the same bone many times: exactly the matrix (scale, big scale and mirrors too)
	float worst = 0;
	for (int i = 0; i < 2000; i++) {
		glm::mat4 m = rnd(true); float unit = 1;
		if (i % 3 == 1) { m = m * glm::scale(glm::mat4(1), glm::vec3(100)); unit = 100; }
		if (i % 5 == 0) m = m * glm::scale(glm::mat4(1), glm::vec3(-1, 1, 1));
		const glm::mat4 p = PackDualQuat(m);
		CHECK(IsDualQuat(p) && !IsDualQuat(m), "mark");
		DualQuatBlend b; b.Add(p, 0.3f); b.Add(p, 0.7f);
		const glm::mat4 r = b.Matrix();
		for (int c = 0; c < 4; c++) worst = std::max(worst, glm::length(r[c] - m[c]) / unit);
	}
	printf("one bone: worst error %.2e\n", worst);
	CHECK(worst < 2e-5f, "one bone is its matrix: %g", worst);
	// Twist of 150 degrees, half and half: linear collapses the radius, dual quaternions keep it
	const glm::mat4 a(1), t = glm::rotate(glm::mat4(1), glm::radians(150.0f), glm::vec3(0, 1, 0));
	const glm::vec4 p(1, 0, 0, 1);
	const float linear = glm::length(glm::vec3((a * 0.5f + t * 0.5f) * p));
	DualQuatBlend b; b.Add(PackDualQuat(a), 0.5f); b.Add(PackDualQuat(t), 0.5f);
	const glm::vec3 d(b.Matrix() * p);
	printf("radius at a 150 degree twist: linear %.3f, dual quaternion %.3f\n", linear, glm::length(d));
	CHECK(linear < 0.3f && std::abs(glm::length(d) - 1) < 1e-5f, "volume kept");
	CHECK(std::abs(glm::degrees(std::atan2(-d.z, d.x)) - 75) < 0.01f, "halfway turn: %f", glm::degrees(std::atan2(-d.z, d.x)));
	// Rigid motion of everything moves the blend rigidly (coordinate invariance)
	worst = 0;
	for (int i = 0; i < 500; i++) {
		glm::mat4 m1 = rnd(false), m2 = rnd(false), w = rnd(false);
		if (std::abs(glm::dot(glm::quat_cast(glm::mat3(m1)), glm::quat_cast(glm::mat3(m2)))) < 0.1f) continue;
		DualQuatBlend x, y; x.Add(PackDualQuat(m1), 0.4f); x.Add(PackDualQuat(m2), 0.6f);
		y.Add(PackDualQuat(w * m1), 0.4f); y.Add(PackDualQuat(w * m2), 0.6f);
		worst = std::max(worst, glm::length(glm::vec3(w * x.Matrix() * glm::vec4(0.3f, 0.7f, -0.2f, 1)) - glm::vec3(y.Matrix() * glm::vec4(0.3f, 0.7f, -0.2f, 1))));
	}
	CHECK(worst < 1e-4f, "invariant: %g", worst);
	printf("%d passed, %d failed\n", pass, fail);
	return fail != 0;
}

}

static LunexTests::Registrar s_Register("DualQuaternion", &Suite_DualQuaternion::RunSuite);
