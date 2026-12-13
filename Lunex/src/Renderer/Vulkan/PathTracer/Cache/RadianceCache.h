#pragma once

/**
 * @file RadianceCache.h
 * @brief World-space radiance cache (hashed voxels, kCacheEntries entries) and whether it is worth
 * its time: what it saves less what it costs, measured; when it loses, it rests for a while (twice
 * as long every time, up to two hours of frames).
 */

#include "Renderer/Vulkan/PathTracer/Core/TraceBuffer.h"

namespace Lunex::PathTrace {

	class RadianceCache {
	public:
		void Create();
		// Forgets what it learnt and what it measured
		void Reset();

		bool IsResting(uint64_t tick) const { return tick < m_RestUntil; }
		// Gain of a frame that used it (ms saved less ms spent); `automatic`: it may rest
		void Judge(float gain, bool automatic, uint64_t tick);

		// Emptied before its next use
		void RequestClear() { m_Clear = true; }
		// Records the clear when one was requested (followed by a barrier for the passes that use it)
		void ClearIfRequested(VkCommandBuffer cmd);

		const Buf& GetKeys() const { return m_Keys; }
		const Buf& GetAccumulated() const { return m_Accumulated; }
		const Buf& GetData() const { return m_Data; }

	private:
		Buf m_Keys, m_Accumulated, m_Data;
		bool m_Clear = true;
		// Smoothed gain, frames it has been looked at, until when it rests and for how long
		float m_Gain = 0.0f;
		uint32_t m_Looked = 0, m_RestFor = 900;
		uint64_t m_RestUntil = 0;
	};

}
