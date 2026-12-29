#pragma once

/**
 * @file Loudness.h
 * @brief How loud a sound is heard to be (ITU-R BS.1770: the ear hears little of the low end, and more of the
 * high one), in LUFS. Two sounds with the same peak can be far apart in this
 */

#include <cstdint>

namespace Lunex {

	struct Loudness {
		static constexpr float kSilence = -70.0f;
		float Whole = kSilence;                             // all of it, without its silences (music, ambience, speech)
		float Loudest = kSilence;                           // its loudest 400 ms: the one to compare effects by
		float Peak = -100.0f;                               // dB of the highest sample. Over 0 it is cut

		// `samples`: interleaved
		static Loudness Measure(const float* samples, uint64_t frames, uint32_t channels, uint32_t rate);
	};

}
