#include "stpch.h"
#include "ScriptBindings.h"
#include "Scripting/ScriptReload.h"
#include "../../../../Lunex-ScriptCore/src/LunexServices.h"

namespace Lunex::ScriptBindings {

	void BindReloadService() {
		static ReloadService t{};
		t.Size = sizeof(t);
		t.IsReloading = []() { return State().Reloading; };
		t.Restore = [](const char* name, int type, void* data) {
			const ScriptReload::Values* values = State().Carried;
			if (!values || !name) return false;
			const auto it = values->find(name);
			return it != values->end() && ScriptReload::Write({ name, static_cast<ScriptFieldType>(type), data }, it->second);
		};
		t.Keep = [](const char* name, int type, void* data) {
			if (!name || !data) return;
			std::vector<ScriptReload::Variable>* kept = State().Kept;
			if (!kept) { LNX_LOG_WARN("KeepVar(\"{0}\"): it only works in Start()", name); return; }
			std::erase_if(*kept, [&](const ScriptReload::Variable& v) { return v.Name == name; });
			kept->push_back({ name, static_cast<ScriptFieldType>(type), data });
		};
		RegisterService("Lunex.Reload", &t);
	}

}
