#include "../Suite.h"
#include "stpch.h"

#include "Renderer/Particles/ParticleRing.h"

#include <cstdio>
#include <vector>

// Slots of the GPU particle emitters: the ring against a simulation that remembers when each particle dies

namespace {

	using namespace Lunex;
	int s_Passed = 0, s_Failed = 0;
	void Check(bool ok, const char* what) {
		if (ok) { s_Passed++; return; }
		s_Failed++;
		std::printf("  FAIL %s\n", what);
	}

	int Run() {
		ParticleRing ring;
		ring.Reset(10);
		Check(!ring.IsBusy(), "a new ring holds nothing");
		auto born = ring.Step(0.1f, 6, 1.0f);
		Check(born.First == 0 && born.Count == 6 && ring.GetLive() == 6, "the first ones start at 0");
		born = ring.Step(0.1f, 6, 1.0f);
		Check(born.First == 6 && born.Count == 4 && ring.GetLive() == 10, "no more births than free slots");
		born = ring.Step(0.1f, 100, 1.0f);
		Check(born.Count == 0 && ring.GetLive() == 10, "full: none is born over a living one");
		born = ring.Step(0.85f, 100, 1.0f);
		Check(born.First == 0 && born.Count == 6 && ring.GetLive() == 10, "past the end it goes on at 0, where the first ones died");
		Check(ring.GetBorn() == 16, "births are counted across turns");
		ring.Step(0.9f, 0, 1.0f);
		Check(ring.IsBusy(), "still busy while one can be alive");
		ring.Step(0.2f, 0, 1.0f);
		Check(!ring.IsBusy(), "nothing to do once all of them died");

		// A life made shorter while older ones are still alive
		ring.Reset(100);
		ring.Step(0.0f, 1, 5.0f);
		ring.Step(1.0f, 1, 0.1f);
		ring.Step(1.0f, 0, 0.1f);
		Check(ring.GetLive() == 2, "the oldest lives what it was born with, and those after it wait");

		// A lot of room and a slow emitter: the work follows the living, not the room
		ring.Reset(1000000);
		for (int i = 0; i < 100000; i++) ring.Step(0.01f, 10, 1.0f);
		Check(ring.GetLive() >= 1000 && ring.GetLive() <= 1020, "only the slots of the last second are visited");

		// Uneven steps against a simulation that remembers when each one dies
		ring.Reset(500);
		std::vector<float> dies(500, -1.0f);
		float now = 0.0f;
		bool inside = true, kept = true;
		uint32_t seed = 7;
		for (int i = 0; i < 4000; i++) {
			seed = seed * 1664525u + 1013904223u;
			const float dt = 0.02f + static_cast<float>(seed >> 24) * 0.0001f;
			const bool pause = (i / 200) % 3 == 2;   // (it stops now and then, and dies out)
			const uint32_t count = pause ? 0 : (seed >> 8) % 5;
			now += dt;
			const auto r = ring.Step(dt, count, 2.0f);
			for (uint32_t k = 0; k < r.Count; k++) {
				float& slot = dies[(r.First + k) % 500];
				kept &= slot <= now;   // (200 births a second at most that live 2 seconds)
				slot = now + 2.0f * static_cast<float>((seed >> 4) % 100) / 100.0f;
			}
			// The slots the shaders do not visit, going back from the last birth
			for (uint32_t k = ring.GetLive(); k < 500; k++) inside &= dies[(r.First + r.Count + 1000 - 1 - k) % 500] <= now + 1e-2f;
		}
		Check(inside, "every living particle is in a slot that is visited");
		Check(kept, "no birth takes the place of a living one while there is room");
		std::printf("Particle ring: %d passed, %d failed\n", s_Passed, s_Failed);
		return s_Failed;
	}

	static LunexTests::Registrar s_Registrar("ParticleRing", Run);

}
