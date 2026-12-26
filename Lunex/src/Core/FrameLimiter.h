#pragma once

/**
 * @file FrameLimiter.h
 * @brief Holds a loop to a number of frames per second: a high resolution timer for most of the wait, then a
 * short spin for the last half millisecond. Late frames don't pile up.
 */

#include <chrono>

namespace Lunex {

	class FrameLimiter {
	public:
		FrameLimiter() = default;
		~FrameLimiter();
		FrameLimiter(const FrameLimiter&) = delete;
		FrameLimiter& operator=(const FrameLimiter&) = delete;

		// Once a frame. 0 or less: no limit
		void Wait(int framesPerSecond);

	private:
		std::chrono::steady_clock::time_point m_FrameStart{};
		void* m_Timer = nullptr;
	};

}
