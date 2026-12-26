#pragma once

/**
 * @file ParticleRing.h
 * @brief Which slots of a GPU emitter's memory are in use: particles are born one after the other around a ring, so
 * the CPU knows where the new ones go and which slots can hold a living one without reading anything back.
 */

#include <algorithm>
#include <cstdint>
#include <deque>

namespace Lunex {

	class ParticleRing {
	public:
		struct Range { uint32_t First = 0, Count = 0; };   // slots, going on at 0 after the last one

		// Empty, with room for `capacity`
		void Reset(uint32_t capacity) { *this = {}; m_Capacity = capacity; }

		// `seconds` go by, then `count` particles are born that live `life` at most: as many as
		// there is room for (none takes the place of one that can be alive, as in the CPU simulation)
		Range Step(float seconds, uint32_t count, float life) {
			m_Now += seconds;
			while (!m_Births.empty() && m_Births.front().Dies <= m_Now) { m_Live -= m_Births.front().Count; m_Births.pop_front(); }
			if (m_Births.empty()) m_Now = 0.0;   // (a clock that starts over keeps its precision)
			const Range born{ m_Head, std::min(count, m_Capacity - m_Live) };
			if (born.Count == 0) return born;
			m_Births.push_back({ m_Now + life, born.Count });
			m_Live += born.Count;
			m_Head = (born.First + born.Count) % m_Capacity;
			m_Born += born.Count;
			return born;
		}

		uint32_t GetCapacity() const { return m_Capacity; }
		// Slots before the last birth, the new ones included, where one can be alive (one born later waits for those before it)
		uint32_t GetLive() const { return m_Live; }
		uint32_t GetBorn() const { return m_Born; }   // since Reset (random numbers of each birth)
		bool IsBusy() const { return m_Live > 0; }

	private:
		struct Births { double Dies; uint32_t Count; };
		std::deque<Births> m_Births;
		double m_Now = 0.0;
		uint32_t m_Capacity = 0, m_Head = 0, m_Live = 0, m_Born = 0;
	};

}
