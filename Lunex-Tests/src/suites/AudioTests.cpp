// How loud a sound is by distance: the curve the editor draws is the one that is played
#include "../Suite.h"
#include "stpch.h"
#include "Audio/AudioAsset.h"

#include <cmath>
#include <cstdio>

namespace Suite_Audio {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}
	bool Near(float a, float b) { return std::abs(a - b) < 1e-3f; }

	int Run() {
		AudioSpatial s;
		Check(s.Gain(1000.0f) == 1.0f, "a sound without a place is heard the same everywhere");
		s.Enabled = true;
		s.MinDistance = 2.0f;
		s.MaxDistance = 40.0f;
		for (AudioRolloff shape : { AudioRolloff::Inverse, AudioRolloff::Linear, AudioRolloff::Exponential }) {
			s.Rolloff = shape;
			Check(Near(s.Gain(0.0f), 1.0f) && Near(s.Gain(2.0f), 1.0f), "full volume up to the nearest distance");
			Check(Near(s.Gain(40.0f), 0.0f) && Near(s.Gain(60.0f), 0.0f), "silent from the farthest distance");
			bool down = true;
			for (float d = 2.0f; d < 40.0f; d += 0.5f) down &= s.Gain(d + 0.5f) <= s.Gain(d) + 1e-6f;
			Check(down, "never louder farther away");
		}
		s.Rolloff = AudioRolloff::Inverse;
		Check(Near(s.Gain(4.0f), 0.5f), "inverse: half at twice the distance");
		s.Rolloff = AudioRolloff::Linear;
		Check(Near(s.Gain(21.0f), 0.5f), "linear: half in the middle");
		s.Rolloff = AudioRolloff::None;
		Check(s.Gain(500.0f) == 1.0f, "none: distance does not matter");
		s.Rolloff = AudioRolloff::Inverse;
		s.MinDistance = s.MaxDistance = 5.0f;
		Check(std::isfinite(s.Gain(5.0f)) && Near(s.Gain(9.0f), 0.0f), "the two distances the same");

		printf("Audio: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("Audio", Run);

}
