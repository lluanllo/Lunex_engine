// Last frame's matrices of thousands of objects (TransformHistory), for motion vectors
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/TransformHistory.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cstdio>

namespace Suite_TransformHistory {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	glm::mat4 At(float x) { return glm::translate(glm::mat4(1.0f), glm::vec3(x, 0.0f, 0.0f)); }

	void History() {
		TransformHistory h;
		h.BeginFrame();
		bool none = true;
		for (uint64_t k = 0; k < 1000; k++) none &= h.Step(k << 32, At(static_cast<float>(k))) == nullptr;
		Check(none, "nothing has a previous matrix in the first frame");

		h.BeginFrame();
		bool same = true;
		for (uint64_t k = 0; k < 1000; k++) { const glm::mat4* p = h.Step(k << 32, At(static_cast<float>(k) + 1.0f)); same &= p && (*p)[3].x == static_cast<float>(k); }
		Check(same, "same order: last frame's matrices");

		// Some leave, some are new, and the order is turned around
		h.BeginFrame();
		bool turned = true, fresh = true;
		for (int k = 1499; k >= 0; k -= 3) {
			const glm::mat4* p = h.Step(static_cast<uint64_t>(k) << 32, At(0.0f));
			if (k < 1000) turned &= p && (*p)[3].x == static_cast<float>(k) + 1.0f;
			else fresh &= p == nullptr;
		}
		Check(turned, "another order: every object still finds its own");
		Check(fresh, "objects that were not there have none");

		h.BeginFrame();
		Check(h.Step(static_cast<uint64_t>(1) << 32, At(0.0f)) == nullptr, "one that was away a frame has none");
		h.Clear();
		h.BeginFrame();
		Check(h.Step(0, At(0.0f)) == nullptr, "nothing is left after Clear");
	}

	int Run() {
		History();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Suite("TransformHistory", Run);

}
