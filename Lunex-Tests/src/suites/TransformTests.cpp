// Transform: a matrix taken apart into position, angles and scale must give the same matrix back.
// The hierarchy depends on it (reparenting, bodies and gizmos write local transforms this way)
#include "../Suite.h"
#include "stpch.h"
#include "Math/Math.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <cmath>
#include <cstdio>
#include <random>

namespace Suite_Transform {

	int g_Pass = 0, g_Fail = 0;

	glm::mat4 Compose(const glm::vec3& t, const glm::vec3& r, const glm::vec3& s) {   // TransformComponent::GetTransform
		return glm::translate(glm::mat4(1.0f), t) * glm::toMat4(glm::quat(r)) * glm::scale(glm::mat4(1.0f), s);
	}

	void RoundTrip(const glm::vec3& t, const glm::vec3& r, const glm::vec3& s, const char* what) {
		const glm::mat4 matrix = Compose(t, r, s);
		glm::vec3 t2, r2, s2;
		float error = Lunex::Math::DecomposeTransform(matrix, t2, r2, s2) ? 0.0f : 1.0f;
		const glm::mat4 back = Compose(t2, r2, s2);
		for (int c = 0; c < 4; c++)
			for (int i = 0; i < 4; i++) error = std::max(error, std::abs(back[c][i] - matrix[c][i]));
		if (error < 1e-4f) { g_Pass++; return; }   // (NaN fails too)
		g_Fail++;
		printf("FAIL %s: angles %.4f %.4f %.4f -> %.4f %.4f %.4f, error %f\n", what, r.x, r.y, r.z, r2.x, r2.y, r2.z, error);
	}

	int RunSuite() {
		const float quarter = glm::half_pi<float>();
		const glm::vec3 one(1.0f);
		// Every combination of quarter turns: Y at +-90 is where X and Z turn around the same line
		for (int x = -2; x <= 2; x++)
			for (int y = -2; y <= 2; y++)
				for (int z = -2; z <= 2; z++) RoundTrip({ 1, 2, 3 }, glm::vec3(x, y, z) * quarter, one, "quarter turns");

		std::mt19937 random(7);
		std::uniform_real_distribution<float> angle(-glm::pi<float>(), glm::pi<float>()), size(0.2f, 3.0f), near(-1e-3f, 1e-3f);
		for (int i = 0; i < 500; i++) {
			const glm::vec3 r(angle(random), angle(random), angle(random)), s(size(random), size(random), size(random));
			RoundTrip({ angle(random), 0, 5 }, r, s, "any");
			RoundTrip({ 0, 0, 0 }, { r.x, quarter + near(random), r.z }, s, "almost straight up");
			RoundTrip({ 0, 0, 0 }, r, s * glm::vec3(1, -1, 1), "mirrored");
		}
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("Transform", &Suite_Transform::RunSuite);
