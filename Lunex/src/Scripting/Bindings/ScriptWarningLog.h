#pragma once

/**
 * @file ScriptWarningLog.h
 * @brief Which of the warnings of the script functions have been said already: each one (function,
 * whom it was about, what was wrong) once, and no more than Limit of them until it is cleared.
 * No engine types, so that Lunex-Tests can build it.
 */

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_set>

namespace Lunex::ScriptBindings {

	class WarningLog {
	public:
		enum class Answer {
			Say,          // new: log it
			SayNoMore,    // the first one over the limit: log that the rest are kept quiet
			Quiet
		};
		static constexpr size_t Limit = 100;

		// `subject` tells one entity from another (0: none); `detail` is the name that was not found
		Answer Add(std::string_view function, uint64_t subject, std::string_view problem, std::string_view detail = {});
		void Clear();

	private:
		std::unordered_set<uint64_t> m_Said;   // hashes: a repeated call builds no string
		bool m_Full = false;
	};

}
