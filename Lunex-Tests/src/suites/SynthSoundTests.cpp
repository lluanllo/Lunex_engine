// The sounds that the engine makes itself: length, level, no seam in the ones that go round
#include "../Suite.h"
#include "Audio/AudioAsset.h"
#include "Audio/SynthSounds.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace Suite_SynthSounds {

using namespace Lunex;
static int pass = 0, fail = 0;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int RunSuite() {
	for (const std::string& name : SynthSounds::Names()) {
		const auto pcm = SynthSounds::Make(name);
		CHECK(pcm && pcm->Channels == 1 && pcm->Frames == pcm->Samples.size(), "%s: made", name.c_str());
		if (!pcm) continue;
		double sum = 0.0, mean = 0.0;
		float peak = 0.0f, step = 0.0f;
		bool sane = true;
		for (size_t i = 0; i < pcm->Samples.size(); i++) {
			const float v = pcm->Samples[i];
			sane &= std::isfinite(v);
			peak = std::max(peak, std::abs(v)); sum += v * v; mean += v;
			if (i) step = std::max(step, std::abs(v - pcm->Samples[i - 1]));
		}
		const double rms = std::sqrt(sum / pcm->Samples.size());
		mean /= pcm->Samples.size();
		printf("%-10s %.1f s, peak %.2f, rms %.3f, mean %.4f\n", name.c_str(), pcm->Seconds(), peak, rms, mean);
		CHECK(sane && peak <= 1.0f && peak > 0.3f, "%s: peak %g", name.c_str(), peak);
		CHECK(std::abs(mean) < 0.01, "%s: it is not centred: %g", name.c_str(), mean);
		if (name == "Explosion" || name == "Splash" || name.find("Thunder") != std::string::npos) CHECK(std::abs(pcm->Samples.back()) < 0.01f && std::abs(pcm->Samples.front()) < 0.05f, "%s: it begins and ends in silence", name.c_str());
		else {
			CHECK(rms > 0.08 && rms < 0.15, "%s: level %g", name.c_str(), rms);
			CHECK(std::abs(pcm->Samples.front() - pcm->Samples.back()) <= step, "%s: a seam", name.c_str());
		}
		CHECK(SynthSounds::Make(name)->Samples == pcm->Samples, "%s: always the same", name.c_str());
		if (const char* to = std::getenv("LUNEX_SYNTH_OUT"))   // (to look at them, or to listen)
			if (FILE* f = std::fopen((std::string(to) + "/" + name + ".f32").c_str(), "wb")) { std::fwrite(pcm->Samples.data(), 4, pcm->Samples.size(), f); std::fclose(f); }
	}
	CHECK(!SynthSounds::Make("Nothing") && SynthSounds::IsOne("a/Fire.synth") && !SynthSounds::IsOne("a/Fire.wav"), "names");
	printf("%d passed, %d failed\n", pass, fail);
	return fail != 0;
}

static LunexTests::Registrar s_Registrar("SynthSounds", RunSuite);
}
