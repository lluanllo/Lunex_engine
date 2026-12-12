#include "stpch.h"
#include "GameSettings.h"

#include <map>

namespace Lunex::GameSettings {

	namespace {
		// Value of every option before the game first changed it
		std::map<std::string, SettingValue>& Originals() {
			static std::map<std::string, SettingValue> originals;
			return originals;
		}
	}

	bool Get(const std::string& path, SettingValue& out) { return SettingsAccess::Get(path, out); }

	bool Set(const std::string& path, const SettingValue& value) {
		SettingValue before;
		if (!SettingsAccess::Get(path, before) || !SettingsAccess::Set(path, value)) return false;
		Originals().try_emplace(path, before);
		return true;
	}

	void Undo() {
		for (const auto& [path, value] : Originals()) SettingsAccess::Set(path, value);
		Originals().clear();
	}

}
