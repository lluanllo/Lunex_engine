#include "stpch.h"
#include "FrameLimiter.h"

#include <algorithm>
#include <thread>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace Lunex {

	FrameLimiter::~FrameLimiter() {
#ifdef _WIN32
		if (m_Timer) CloseHandle(m_Timer);
#endif
	}

	void FrameLimiter::Wait(int framesPerSecond) {
		const auto now = std::chrono::steady_clock::now();
		if (framesPerSecond <= 0 || m_FrameStart.time_since_epoch().count() == 0) { m_FrameStart = now; return; }
		const auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(1.0 / framesPerSecond));
		const auto target = m_FrameStart + period;
		if (now < target) {
			const auto wait = std::chrono::duration_cast<std::chrono::microseconds>(target - now) - std::chrono::microseconds(500);
			if (wait.count() > 0) {
#ifdef _WIN32
				if (!m_Timer) m_Timer = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
				LARGE_INTEGER due;
				due.QuadPart = -static_cast<LONGLONG>(wait.count() * 10);   // 100 ns units, relative
				if (m_Timer && SetWaitableTimer(m_Timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(m_Timer, INFINITE);
				else std::this_thread::sleep_for(wait);
#else
				std::this_thread::sleep_for(wait);   // already precise on Linux
#endif
			}
			while (std::chrono::steady_clock::now() < target) std::this_thread::yield();
		}
		// Late frames don't pile up: the next one counts from now
		m_FrameStart = std::max(target, std::chrono::steady_clock::now() - period);
	}

}
