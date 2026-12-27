#pragma once

/**
 * @file AudioSlice.h
 * @brief The stretch of an audio file that is played. The file is not touched
 */

#include <algorithm>
#include <cstdint>

namespace Lunex {

	struct AudioSlice {
		float From = 0.0f, To = 0.0f;                       // seconds. To = 0: until the end

		static constexpr double kShortest = 0.005;

		bool IsWhole() const { return From <= 0.0f && To <= 0.0f; }
		bool operator==(const AudioSlice&) const = default;

		// First frame, and how many. One that says nothing sensible for this file plays all of it
		struct Range { uint64_t First = 0, Count = 0; };
		Range In(uint64_t frames, double rate) const {
			const double total = rate > 0.0 ? static_cast<double>(frames) / rate : 0.0;
			const double from = std::clamp(static_cast<double>(From), 0.0, total), to = To > 0.0f ? std::min(static_cast<double>(To), total) : total;
			if (!(to - from >= kShortest)) return { 0, frames };
			const auto first = std::min(static_cast<uint64_t>(from * rate + 0.5), frames), last = std::min(static_cast<uint64_t>(to * rate + 0.5), frames);
			return { first, last - first };
		}
		double Length(double total) const {
			const double from = std::clamp(static_cast<double>(From), 0.0, total), to = To > 0.0f ? std::min(static_cast<double>(To), total) : total;
			return to - from >= kShortest ? to - from : total;
		}
	};

}
