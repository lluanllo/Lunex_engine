#include "../Suite.h"
#include "stpch.h"

#include "Audio/AudioSpace.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdio>

// Zones, walls and parameters of the audio

namespace {

	using namespace Lunex;
	int s_Passed = 0, s_Failed = 0;
	void Check(bool ok, const char* what) {
		if (ok) { s_Passed++; return; }
		s_Failed++;
		std::printf("  FAIL %s\n", what);
	}
	bool Near(float a, float b) { return std::abs(a - b) < 1e-3f; }

	int Run() {
		using namespace AudioSpace;
		// Turned a quarter and scaled: the box is still in metres, along its own axes
		const glm::mat4 world = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(10, 0, 0)), glm::radians(90.0f), glm::vec3(0, 1, 0)), glm::vec3(5.0f));
		const glm::mat4 toLocal = glm::inverse(Frame(world));
		const glm::vec3 size(8, 4, 2);
		auto at = [&](const glm::vec3& p) { return Presence(OutsideBox(glm::vec3(toLocal * glm::vec4(p, 1)), size), 2.0f); };
		Check(Near(at({ 10, 0, 3.9f }), 1.0f), "inside along the long side, that points to Z");
		Check(Near(at({ 12, 0, 0 }), 0.5f), "one metre outside of the short side");
		Check(Near(at({ 14, 0, 0 }), 0.0f), "past the falloff");
		Check(Near(Presence(OutsideSphere({ 9, 0, 0 }, 8.0f), 4.0f), 0.75f), "sphere");
		Check(Near(Presence(0.5f, 0.0f), 0.0f) && Near(Presence(0.0f, 0.0f), 1.0f), "no falloff");

		const auto w = Weights({ { 1.0f, 0 }, { 0.25f, 1 }, { 0.5f, 0 } });
		Check(Near(w[0], 0.75f) && Near(w[1], 0.25f) && Near(w[2], 0.375f), "a house covers the forest as one goes in");
		const auto in = Weights({ { 1.0f, 0 }, { 1.0f, 1 } });
		Check(Near(in[0], 0.0f) && Near(in[1], 1.0f), "inside, only the house");

		Check(Blocks("Glass") < Blocks("Wood") && Blocks("Wood") < Blocks("Stone") && Near(Blocks(""), 1.0f), "walls by surface");
		Check(Near(Behind(Behind(0.0f, 0.5f), 0.5f), 0.75f), "two windows");

		Check(Near(Map(1.5f, 0, 3), 0.5f) && Near(Map(5, 20, 0), 0.75f) && Near(Map(30, 20, 0), 0.0f), "ranges, also backwards");
		Check(Near(Hours(23, 21, 5), 1.0f) && Near(Hours(2, 21, 5), 1.0f) && Near(Hours(12, 21, 5), 0.0f), "a night past midnight");
		Check(Near(Hours(20.5f, 21, 5), 0.5f) && Near(Hours(5.25f, 21, 5), 0.75f), "dusk and dawn");
		Check(Near(Follow(0, 1, 0.5f, 2, 8), 0.25f) && Near(Follow(1, 0, 0.8f, 2, 8), 0.9f) && Near(Follow(0.9f, 1, 1, 2, 8), 1.0f) && Near(Follow(0, 1, 0.1f, 0, 0), 1.0f), "rises fast, falls slowly");

		std::printf("AudioSpace: %d passed, %d failed\n", s_Passed, s_Failed);
		return s_Failed;
	}

	static LunexTests::Registrar s_Registrar("AudioSpace", Run);

}
