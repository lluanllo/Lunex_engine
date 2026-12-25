#include "stpch.h"
#include "ScriptWarningLog.h"

#include <functional>

namespace Lunex::ScriptBindings {

	WarningLog::Answer WarningLog::Add(std::string_view function, uint64_t subject, std::string_view problem, std::string_view detail) {
		const std::hash<std::string_view> hash;
		uint64_t key = subject;
		for (std::string_view part : { function, problem, detail })
			key ^= static_cast<uint64_t>(hash(part)) + 0x9e3779b97f4a7c15ull + (key << 6) + (key >> 2);

		if (m_Said.count(key)) return Answer::Quiet;
		if (m_Said.size() < Limit) {
			m_Said.insert(key);
			return Answer::Say;
		}
		if (m_Full) return Answer::Quiet;
		m_Full = true;
		return Answer::SayNoMore;
	}

	void WarningLog::Clear() {
		m_Said.clear();
		m_Full = false;
	}

}
