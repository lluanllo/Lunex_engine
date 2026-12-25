#include "stpch.h"
#include "ScriptWarnings.h"
#include "ScriptWarningLog.h"

#include <string_view>

namespace Lunex::ScriptBindings {

	namespace {
		WarningLog& Said() {
			static WarningLog log;
			return log;
		}

		void SayNoMore() {
			LNX_LOG_WARN("Script: {0} warnings about calls that did nothing were given; the rest are kept quiet until the next play", WarningLog::Limit);
		}
	}

	void Warn(const char* function, void* handle, const char* problem, const char* detail) {
		if (!CurrentScene()) return;
		Entity entity = EntityOf(handle);
		std::string_view name;
		if (entity && entity.HasComponent<TagComponent>()) name = entity.GetComponent<TagComponent>().Tag;
		// Entities of the same name count as one
		const uint64_t subject = entity ? std::hash<std::string_view>()(name) : reinterpret_cast<uintptr_t>(handle);

		const auto answer = Said().Add(function, subject, entity ? problem : "", entity && detail ? detail : "");
		if (answer == WarningLog::Answer::SayNoMore) SayNoMore();
		if (answer != WarningLog::Answer::Say) return;
		if (!entity) LNX_LOG_WARN("Script: {0}: {1}; nothing was done", function, handle ? "called on an entity that was destroyed" : "called with no entity");
		else if (detail) LNX_LOG_WARN("Script: {0}: entity '{1}' {2} '{3}'", function, name, problem, detail);
		else LNX_LOG_WARN("Script: {0}: entity '{1}' {2}", function, name, problem);
	}

	void WarnCall(const char* function, const char* problem, const char* detail) {
		const auto answer = Said().Add(function, 0, problem, detail ? detail : "");
		if (answer == WarningLog::Answer::SayNoMore) SayNoMore();
		if (answer != WarningLog::Answer::Say) return;
		if (detail) LNX_LOG_WARN("Script: {0}: {1} '{2}'", function, problem, detail);
		else LNX_LOG_WARN("Script: {0}: {1}", function, problem);
	}

	void ResetWarnings() { Said().Clear(); }

}
