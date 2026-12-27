// How loud a sound is heard to be (ITU-R BS.1770), and the stretch of a file that is played

#include "../Suite.h"
#include "Audio/AudioSlice.h"
#include "Audio/Loudness.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace Suite_Loudness {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;
	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}
	bool Near(double a, double b, double by) { return std::abs(a - b) < by; }

	std::vector<float> Sine(double hz, double amplitude, double seconds, uint32_t channels, uint32_t rate) {
		std::vector<float> out(static_cast<size_t>(seconds * rate) * channels);
		for (size_t i = 0; i < out.size() / channels; i++)
			for (uint32_t c = 0; c < channels; c++) out[i * channels + c] = static_cast<float>(amplitude * std::sin(2.0 * 3.14159265358979 * hz * i / rate));
		return out;
	}
	Loudness Of(const std::vector<float>& samples, uint32_t channels, uint32_t rate) { return Loudness::Measure(samples.data(), samples.size() / channels, channels, rate); }

	void Levels() {
		// The reference of the recommendation: a full sine of 997 Hz in one channel is -3.01
		const Loudness full = Of(Sine(997.0, 1.0, 2.0, 1, 48000), 1, 48000);
		Check(Near(full.Whole, -3.01, 0.1) && Near(full.Loudest, -3.01, 0.1), "a full sine is -3 LUFS");
		Check(Near(full.Peak, 0.0, 0.01), "and its peak 0 dB");
		Check(Near(Of(Sine(997.0, 1.0, 2.0, 2, 48000), 2, 48000).Whole, 0.0, 0.1), "in both ears 3 dB more");
		Check(Near(Of(Sine(997.0, 0.1, 2.0, 1, 48000), 1, 48000).Whole, -23.01, 0.1), "ten times lower, 20 dB less");
		for (uint32_t rate : { 22050u, 44100u, 96000u })
			Check(Near(Of(Sine(997.0, 1.0, 2.0, 1, rate), 1, rate).Whole, -3.01, 0.15), "the same at any sample rate");
		const float low = Of(Sine(40.0, 0.5, 2.0, 1, 48000), 1, 48000).Whole, high = Of(Sine(4000.0, 0.5, 2.0, 1, 48000), 1, 48000).Whole;
		Check(high - low > 6.0f, "the same sine is louder high than low");
	}

	void Gates() {
		// A second of sound and nine of silence: as loud as the second
		std::vector<float> samples = Sine(997.0, 1.0, 1.0, 1, 48000);
		samples.resize(48000 * 10, 0.0f);
		const Loudness gated = Of(samples, 1, 48000);
		Check(gated.Whole > -4.0f, "the silences do not count");
		Check(Near(gated.Loudest, -3.01, 0.1), "nor for its loudest moment");
		const Loudness silent = Of(std::vector<float>(48000, 0.0f), 1, 48000);
		Check(silent.Whole == Loudness::kSilence && silent.Loudest == Loudness::kSilence, "silence is silence");
		const Loudness none = Loudness::Measure(nullptr, 0, 1, 48000);
		Check(none.Whole == Loudness::kSilence && none.Loudest == Loudness::kSilence, "no sound at all");
		const Loudness click = Of(Sine(997.0, 1.0, 0.05, 1, 48000), 1, 48000);
		Check(std::isfinite(click.Loudest) && click.Loudest > Loudness::kSilence && click.Loudest < 0.0f, "one shorter than 400 ms has a loudness too");
	}

	void Slices() {
		const auto is = [](AudioSlice::Range r, uint64_t first, uint64_t count) { return r.First == first && r.Count == count; };
		Check(is(AudioSlice{}.In(48000, 48000.0), 0, 48000) && AudioSlice{}.IsWhole(), "nothing said: all of it");
		Check(is(AudioSlice{ 0.25f, 0.75f }.In(48000, 48000.0), 12000, 24000), "a stretch");
		Check(is(AudioSlice{ 0.25f, 0.0f }.In(48000, 48000.0), 12000, 36000), "until the end");
		Check(is(AudioSlice{ 0.5f, 9.0f }.In(48000, 48000.0), 24000, 24000), "an end past the end");
		Check(is(AudioSlice{ 0.7f, 0.2f }.In(48000, 48000.0), 0, 48000) && is(AudioSlice{ 5.0f, 0.0f }.In(48000, 48000.0), 0, 48000), "one that makes no sense plays all");
		Check(is(AudioSlice{ 0.1f, 0.2f }.In(0, 48000.0), 0, 0) && is(AudioSlice{ 0.1f, 0.2f }.In(100, 0.0), 0, 100), "an empty file, or one without a rate");
		Check(Near(AudioSlice{ 0.25f, 0.75f }.Length(1.0), 0.5, 1e-6) && Near(AudioSlice{ 3.0f, 4.0f }.Length(1.0), 1.0, 1e-6), "its length goes with it");
	}

	int Run() {
		Levels();
		Gates();
		Slices();
		printf("%d ok, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}
}

static LunexTests::Registrar s_Register("Loudness", &Suite_Loudness::Run);
