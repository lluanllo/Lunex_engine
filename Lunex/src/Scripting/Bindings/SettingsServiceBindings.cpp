#include "stpch.h"
#include "ScriptBindings.h"
#include "Project/Settings/SettingsAccess.h"

#include <map>

// "Lunex.Settings": any option of the project settings by its path (SettingsAccess). What scripts
// change goes back when the game stops: the project autosave must not keep a game's changes

namespace Lunex::ScriptBindings {

	namespace {
		// Value of every option before the first change scripts made to it
		std::map<std::string, SettingValue>& Originals() {
			static std::map<std::string, SettingValue> originals;
			return originals;
		}

		bool Change(const char* path, const SettingValue& value) {
			if (!path) return false;
			SettingValue before;
			if (!SettingsAccess::Get(path, before)) return false;
			if (!SettingsAccess::Set(path, value)) return false;
			Originals().try_emplace(path, before);
			return true;
		}
	}

	void BindSettingsService() {
		static SettingsService t{};
		t.Size = sizeof(SettingsService);
		t.Get = [](const char* path, float* out4) {
			SettingValue v;
			if (!path || !SettingsAccess::Get(path, v)) return -1;
			for (int i = 0; i < 4; i++) out4[i] = v.Numbers[i];
			return v.Count;
		};
		t.Set = [](const char* path, const float* numbers, int count) {
			if (!numbers || count < 1 || count > 4) return false;
			SettingValue v;
			v.Count = count;
			for (int i = 0; i < count; i++) v.Numbers[i] = numbers[i];
			return Change(path, v);
		};
		t.GetText = [](const char* path, char* out, int size) {
			SettingValue v;
			if (!path || !SettingsAccess::Get(path, v) || v.Count != 0) return -1;
			return CopyText(v.Text, out, size);
		};
		t.SetText = [](const char* path, const char* text) {
			if (!text) return false;
			SettingValue v;
			v.Text = text;
			return Change(path, v);
		};
		RegisterService("Lunex.Settings", &t);
	}

	void EndSettingsPlay() {
		for (const auto& [path, value] : Originals()) SettingsAccess::Set(path, value);
		Originals().clear();
	}

}
