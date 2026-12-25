#include "stpch.h"
#include "EyeAdaptation.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kMiddleGrey = 0.18f;
		// Part of the image that is metered, from the darkest pixel to the brightest
		constexpr float kDarkest = 0.4f, kBrightest = 0.92f;
	}

	bool EyeAdaptation::Meter(const uint32_t (&bins)[kBins], float& stops) {
		double total = 0.0;
		for (uint32_t n : bins) total += n;
		if (total <= 0.0) return false;
		const double from = total * kDarkest, to = total * kBrightest;
		double before = 0.0, sum = 0.0, counted = 0.0;
		for (uint32_t i = 0; i < kBins; i++) {
			const double after = before + bins[i];
			const double inside = std::min(after, to) - std::max(before, from);
			if (inside > 0.0) {
				sum += inside * (kMinStop + (kMaxStop - kMinStop) * (i + 0.5) / kBins);
				counted += inside;
			}
			before = after;
		}
		if (counted <= 0.0) return false;
		stops = static_cast<float>(sum / counted);
		return true;
	}

	float EyeAdaptation::Target(const EyeAdaptationSettings& settings, float stops) {
		// (part of the way: a night that is fully compensated looks like a day)
		const float wanted = (std::log2(kMiddleGrey) - stops) * std::clamp(settings.Amount, 0.0f, 1.0f);
		return std::clamp(wanted, -std::max(settings.Bright, 0.0f), std::max(settings.Dark, 0.0f));
	}

	void EyeAdaptation::Step(const EyeAdaptationSettings& settings, const uint32_t (&bins)[kBins], float seconds) {
		float stops = 0.0f;
		if (!Meter(bins, stops)) return;
		const float target = Target(settings, stops);
		if (!m_Seen) { m_Stops = target; m_Seen = true; return; }
		const float speed = target < m_Stops ? settings.ToLight : settings.ToDark;
		m_Stops += (target - m_Stops) * (1.0f - std::exp(-std::max(speed, 0.0f) * std::max(seconds, 0.0f)));
	}

	float EyeAdaptation::Exposure() const { return std::exp2(m_Stops); }

}
