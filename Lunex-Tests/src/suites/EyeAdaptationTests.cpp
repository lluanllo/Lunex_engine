// Eye adaptation: how bright an image is by its histogram, and how the exposure follows it in time
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/PostProcess/EyeAdaptation.h"

#include <cmath>
#include <cstdio>

namespace Suite_EyeAdaptation {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	struct Image {
		uint32_t Bins[EyeAdaptation::kBins] = {};
		Image& Add(float luminance, uint32_t samples) {
			const float t = (std::log2(luminance) - EyeAdaptation::kMinStop) / (EyeAdaptation::kMaxStop - EyeAdaptation::kMinStop);
			Bins[static_cast<int>(t * EyeAdaptation::kBins)] += samples;
			return *this;
		}
	};

	bool Near(float a, float b, float slack) { return std::abs(a - b) <= slack; }

	int Run() {
		const float bin = (EyeAdaptation::kMaxStop - EyeAdaptation::kMinStop) / EyeAdaptation::kBins;
		float stops = 0.0f;
		Check(!EyeAdaptation::Meter(Image().Bins, stops), "an image that was not counted has no brightness");
		Check(EyeAdaptation::Meter(Image().Add(4.0f, 1000).Bins, stops) && Near(stops, 2.0f, bin), "an even image is as bright as its pixels");
		Check(EyeAdaptation::Meter(Image().Add(0.25f, 950).Add(4000.0f, 50).Bins, stops) && Near(stops, -2.0f, bin), "a lamp in a corner does not count");

		EyeAdaptationSettings c{ 1.0f, 4.0f, 4.0f, 3.0f, 1.0f };
		const Image dark = Image().Add(0.045f, 1000), bright = Image().Add(1.44f, 1000);   // 2 stops under middle grey, 3 over

		EyeAdaptation eye;
		Check(eye.Exposure() == 1.0f, "nothing seen: the exposure of the settings");
		eye.Step(c, dark.Bins, 1.0f / 60.0f);
		Check(Near(std::log2(eye.Exposure()), 2.0f, bin), "the first image is seen adapted");

		// Out into the light: too bright at first, right in the end, and never past it
		eye.Step(c, bright.Bins, 1.0f / 60.0f);
		Check(std::log2(eye.Exposure()) > 1.5f, "out of the dark it dazzles");
		float last = eye.Exposure();
		bool falls = true;
		for (int i = 0; i < 60; i++) { eye.Step(c, bright.Bins, 1.0f / 60.0f); falls &= eye.Exposure() <= last; last = eye.Exposure(); }
		const float light = 2.0f - std::log2(last);
		for (int i = 0; i < 600; i++) eye.Step(c, bright.Bins, 1.0f / 60.0f);
		Check(falls && Near(std::log2(eye.Exposure()), -3.0f, bin), "and settles without going past");

		for (int i = 0; i < 61; i++) eye.Step(c, dark.Bins, 1.0f / 60.0f);
		Check(std::log2(eye.Exposure()) + 3.0f < light, "getting used to the dark takes longer");

		// The same time in other steps: the same exposure
		EyeAdaptation slow, fast;
		slow.Step(c, dark.Bins, 0.0f); fast.Step(c, dark.Bins, 0.0f);
		for (int i = 0; i < 30; i++) slow.Step(c, bright.Bins, 1.0f / 30.0f);
		for (int i = 0; i < 144; i++) fast.Step(c, bright.Bins, 1.0f / 144.0f);
		Check(Near(slow.Exposure(), fast.Exposure(), 0.001f), "it does not depend on the frame rate");

		c.Dark = 1.0f;
		Check(EyeAdaptation::Target(c, -12.0f) == 1.0f, "no more stops than the settings allow");
		c.Dark = 20.0f; c.Amount = 0.5f;
		Check(Near(EyeAdaptation::Target(c, std::log2(0.18f) - 4.0f), 2.0f, 0.001f), "half the amount compensates half the stops");
		eye.Reset();
		Check(eye.Exposure() == 1.0f, "nothing is left after Reset");
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Suite("EyeAdaptation", Run);

}
