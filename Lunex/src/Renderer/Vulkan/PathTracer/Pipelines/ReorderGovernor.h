#pragma once

/**
 * @file ReorderGovernor.h
 * @brief Online Reordering Governor: which arm of the ray tracing pipeline is faster here
 * (0 without invocation reordering, 1 with it), measured frame by frame. The other one is tried
 * now and then, and it takes over when it is better by a margin.
 */

#include <cstdint>

namespace Lunex::PathTrace {

	struct ReorderGovernor {
		float Cost[2] = { -1.0f, -1.0f };      // ms per million traced pixels, filtered
		int Arm = 1, Trial = -1, Left = 0, Wait = 24;
		uint32_t Skip = 0, Switches = 0;
		uint64_t Scene = 0;

		void Restart(uint64_t scene) { Scene = scene; Cost[0] = Cost[1] = -1.0f; Trial = -1; Wait = 8; Skip = 6; }
		void Sample(int arm, float cost) { float& c = Cost[arm]; c = c < 0.0f ? cost : c + (cost - c) * 0.25f; }
		// Arm of this frame: a trial of `length` frames of the other one every `period` frames
		int Choose(int period, int length) {
			if (Skip > 0) Skip--;
			if (Trial >= 0) {
				if (--Left > 0) return Trial;
				Trial = -1;
				Wait = period;
				// Better by a margin: it stays
				if (Cost[0] > 0.0f && Cost[1] > 0.0f && Cost[1 - Arm] < Cost[Arm] * 0.97f) { Arm = 1 - Arm; Switches++; }
			}
			else if (--Wait <= 0) { Trial = 1 - Arm; Left = length; Cost[Trial] = -1.0f; return Trial; }
			return Arm;
		}
	};

}
