#include "stpch.h"
#include "Loudness.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Lunex {

	namespace {
		struct Biquad {
			double B0 = 1.0, B1 = 0.0, B2 = 0.0, A1 = 0.0, A2 = 0.0, Z1 = 0.0, Z2 = 0.0;
			double operator()(double x) {
				const double y = B0 * x + Z1;
				Z1 = B1 * x - A1 * y + Z2;
				Z2 = B2 * x - A2 * y;
				return y;
			}
		};

		constexpr double kPi = 3.14159265358979323846;

		// The two filters of the standard, which gives them for 48 kHz, at any rate
		Biquad Shelf(double rate) {
			const double k = std::tan(kPi * 1681.974450955533 / rate), q = 0.7071752369554196;
			const double high = std::pow(10.0, 3.999843853973347 / 20.0), band = std::pow(high, 0.4996667741545416), a0 = 1.0 + k / q + k * k;
			return { (high + band * k / q + k * k) / a0, 2.0 * (k * k - high) / a0, (high - band * k / q + k * k) / a0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
		}
		Biquad LowCut(double rate) {
			const double k = std::tan(kPi * 38.13547087602444 / rate), q = 0.5003270373238773, a0 = 1.0 + k / q + k * k;
			return { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
		}

		float ToLufs(double power) { return power > 1e-12 ? std::max(static_cast<float>(-0.691 + 10.0 * std::log10(power)), Loudness::kSilence) : Loudness::kSilence; }
	}

	Loudness Loudness::Measure(const float* samples, uint64_t frames, uint32_t channels, uint32_t rate) {
		Loudness out;
		if (!samples || !frames || !channels || !rate) return out;
		// Power of each 100 ms, all channels together
		const uint64_t step = std::max<uint64_t>(rate / 10, 1);
		std::vector<double> steps((frames + step - 1) / step, 0.0);
		float peak = 0.0f;
		for (uint32_t c = 0; c < channels; c++) {
			// (the fourth of six is the low frequency one, that does not count; those behind count more)
			const double weight = channels == 6 ? (c == 3 ? 0.0 : c > 3 ? 1.41 : 1.0) : 1.0;
			Biquad shelf = Shelf(rate), cut = LowCut(rate);
			for (uint64_t i = 0; i < frames; i++) {
				const float x = samples[i * channels + c];
				peak = std::max(peak, std::abs(x));
				const double y = cut(shelf(x));
				steps[i / step] += weight * y * y;
			}
		}
		out.Peak = peak > 0.0f ? 20.0f * std::log10(peak) : -100.0f;

		// Blocks of 400 ms, one every 100. What is shorter than one is a block with silence after it: so it is heard
		std::vector<double> blocks;
		for (size_t i = 0; i == 0 || i + 4 <= steps.size(); i++) {
			double sum = 0.0;
			for (size_t k = i; k < std::min(i + 4, steps.size()); k++) sum += steps[k];
			blocks.push_back(sum / static_cast<double>(4 * step));
		}
		out.Loudest = ToLufs(*std::max_element(blocks.begin(), blocks.end()));
		// All of it: without the blocks that are silence, and then without those far under the rest
		const auto mean = [&](double over) {
			double sum = 0.0;
			size_t count = 0;
			for (const double b : blocks) if (b > over) { sum += b; count++; }
			return count ? sum / static_cast<double>(count) : 0.0;
		};
		const double silence = std::pow(10.0, (kSilence + 0.691) / 10.0);
		out.Whole = ToLufs(mean(std::max(silence, mean(silence) * 0.1)));
		return out;
	}

}
