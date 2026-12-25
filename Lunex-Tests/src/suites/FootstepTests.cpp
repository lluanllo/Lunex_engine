// Footsteps: when a foot comes down, steps by distance, and the surface a file name says
#include "../Suite.h"
#include "stpch.h"
#include "Gameplay/Footsteps.h"

#include <cmath>
#include <cstdio>

namespace Suite_Footsteps {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	// Steps of a foot that is lifted `lift` meters `rate` times a second, during 10 seconds
	int Walk(float lift, float rate, float fps, float slope = 0.0f) {
		Footsteps::Foot foot;
		int steps = 0;
		for (int i = 0; i < static_cast<int>(fps * 10.0f); i++) {
			const float t = i / fps, wave = std::sin(6.2831853f * rate * t);
			if (foot.Update(0.08f + lift * std::max(wave, 0.0f) + slope * t, 0.95f, 1.0f / fps)) steps++;
		}
		return steps;
	}

	int ByDistance(float speed, float length, float seconds) {
		Footsteps::Stride stride;
		int steps = 0;
		for (int i = 0; i < static_cast<int>(seconds * 60.0f); i++) if (stride.Update(speed / 60.0f, speed, length)) steps++;
		return steps;
	}

	int Run() {
		for (float fps : { 30.0f, 60.0f, 240.0f }) {
			Check(std::abs(Walk(0.15f, 1.0f, fps) - 10) <= 1, "a walk: one step per cycle at any frame rate");
			Check(std::abs(Walk(0.35f, 1.6f, fps) - 16) <= 1, "a run: one step per cycle");
			Check(Walk(0.02f, 1.0f, fps) == 0, "standing and breathing: no steps");
		}
		Check(std::abs(Walk(0.15f, 1.0f, 60.0f, 0.01f) - 10) <= 1, "the ground may change slowly");

		Check(ByDistance(0.0f, 0.75f, 10.0f) == 0, "standing: no steps by distance");
		const int walk = ByDistance(1.5f, 0.75f, 10.0f), run = ByDistance(6.0f, 0.75f, 10.0f);
		Check(std::abs(walk - 20) <= 1, "a walk of 1.5 m/s: a step each step length");
		Check(run > walk && run < walk * 4, "a run: more steps, and longer ones");

		Check(Footsteps::Loudness(0.0f, 5.0f) < Footsteps::Loudness(2.0f, 5.0f) && Footsteps::Loudness(9.0f, 5.0f) == 1.0f, "louder the faster, up to the full volume");
		Check(Footsteps::IsStepEvent("footstep_l") && Footsteps::IsStepEvent("Step") && !Footsteps::IsStepEvent("reload"), "which events are steps");
		Check(Footsteps::GuessSurface("Step_wood_03") == "Wood" && Footsteps::GuessSurface("fs-Asphalt1") == "Concrete" && Footsteps::GuessSurface("click").empty(), "the surface in a file name");

		printf("Footsteps: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("Footsteps", Run);

}
