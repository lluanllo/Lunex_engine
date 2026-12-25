#pragma once

/**
 * @file TransformHistory.h
 * @brief Last frame's matrix of every object of a view, by key. Made for thousands of objects:
 * they usually come in the same order as last frame, and then nothing is searched; the ones that
 * do not are found in a flat table, built only when one is asked for.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex {

	class TransformHistory {
	public:
		// What Step recorded since the last call is now the previous frame
		void BeginFrame() {
			m_Previous.swap(m_Current);
			m_Current.clear();
			m_Next = 0;
			m_Indexed = false;
		}

		// Records the matrix of `key` in this frame; its matrix in the previous one (null: it was not there).
		// Valid until the next BeginFrame. Of several with the same key in a frame, the first counts
		const glm::mat4* Step(uint64_t key, const glm::mat4& now) {
			m_Current.push_back({ now, key });
			if (m_Next >= m_Previous.size() || m_Previous[m_Next].Key != key) {
				const uint32_t found = Find(key);
				if (found == kNone) return nullptr;
				m_Next = found;
			}
			return &m_Previous[m_Next++].Matrix;
		}

		void Clear() { m_Previous.clear(); m_Current.clear(); m_Next = 0; m_Indexed = false; }

	private:
		static constexpr uint32_t kNone = 0xFFFFFFFFu;
		struct Entry { glm::mat4 Matrix; uint64_t Key; };

		size_t Slot(uint64_t key) const { return static_cast<size_t>((key * 0x9E3779B97F4A7C15ull) >> 20) & (m_Table.size() - 1); }

		uint32_t Find(uint64_t key) {
			if (m_Previous.empty()) return kNone;
			if (!m_Indexed) {
				size_t size = 16;
				while (size < m_Previous.size() * 2) size *= 2;
				m_Table.assign(size, kNone);
				for (uint32_t i = 0; i < m_Previous.size(); i++) {
					size_t s = Slot(m_Previous[i].Key);
					while (m_Table[s] != kNone && m_Previous[m_Table[s]].Key != m_Previous[i].Key) s = (s + 1) & (size - 1);
					if (m_Table[s] == kNone) m_Table[s] = i;
				}
				m_Indexed = true;
			}
			for (size_t s = Slot(key); m_Table[s] != kNone; s = (s + 1) & (m_Table.size() - 1))
				if (m_Previous[m_Table[s]].Key == key) return m_Table[s];
			return kNone;
		}

		std::vector<Entry> m_Previous, m_Current;
		std::vector<uint32_t> m_Table;   // open addressing: index in m_Previous
		size_t m_Next = 0;               // the one that follows the last one found
		bool m_Indexed = false;
	};

}
