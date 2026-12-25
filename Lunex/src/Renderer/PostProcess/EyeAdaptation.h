#pragma once

/**
 * @file EyeAdaptation.h
 * @brief The exposure as an eye or a camera sets it: from how bright the image is, a while after it changes.
 * Out of a dark place everything dazzles until the eye closes; back in it, it takes longer to see.
 *
 * A renderer counts its HDR image into a histogram of stops (log2 of the luminance) and gives it to Step
 * every frame; the result multiplies the exposure of the settings. Nothing here knows about a graphics API.
 */

#include <cstdint>

namespace Lunex {

	struct EyeAdaptationSettings {
		float Amount = 1.0f;                  // how much of the difference is made up for: under 1 a night stays darker than a day
		float Dark = 3.0f, Bright = 3.0f;     // stops it opens in the dark and closes in the light, at most
		float ToLight = 2.5f, ToDark = 0.8f;  // how fast it gets used to each (1 / seconds)
	};

	struct EyeAdaptation {
		// ---- The histogram (raster/post/eye_histogram.comp) ----
		static constexpr uint32_t kBins = 128;
		static constexpr float kMinStop = -14.0f, kMaxStop = 14.0f;   // of its first and last bin; what is black falls in the first

		// How bright the image is, in stops: the mean without its darkest and its brightest parts, so
		// neither a lamp nor a shadow in a corner moves it. False when nothing was counted
		static bool Meter(const uint32_t (&bins)[kBins], float& stops);
		// Where the eye ends up looking at an image that bright: stops of exposure over the settings'
		static float Target(const EyeAdaptationSettings& settings, float stops);

		// One frame of `seconds` looking at that image. The first one is seen adapted already
		void Step(const EyeAdaptationSettings& settings, const uint32_t (&bins)[kBins], float seconds);
		// Another scene, or the effect was off: the next frame is seen adapted
		void Reset() { m_Seen = false; m_Stops = 0.0f; }

		// What multiplies the exposure of the settings
		float Exposure() const;

	private:
		float m_Stops = 0.0f;
		bool m_Seen = false;
	};

}
