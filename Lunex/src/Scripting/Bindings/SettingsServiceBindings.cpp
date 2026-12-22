#include "stpch.h"
#include "ScriptBindings.h"
#include "Scripting/Runtime/GameOptions.h"
#include "Scripting/Runtime/GameSettings.h"

// "Lunex.Settings": GameSettings (any option of the project settings by its path)

namespace Lunex::ScriptBindings {

	void BindSettingsService() {
		static SettingsService t{};
		t.Size = sizeof(SettingsService);
		t.Get = [](const char* path, float* out4) {
			SettingValue v;
			if (!path || !out4 || !GameSettings::Get(path, v)) return -1;
			for (int i = 0; i < 4; i++) out4[i] = v.Numbers[i];
			return v.Count;
		};
		t.Set = [](const char* path, const float* numbers, int count) {
			if (!path || !numbers || count < 1 || count > 4) return false;
			SettingValue v;
			v.Count = count;
			for (int i = 0; i < count; i++) v.Numbers[i] = numbers[i];
			return GameSettings::Set(path, v);
		};
		t.GetText = [](const char* path, char* out, int size) {
			SettingValue v;
			if (!path || !GameSettings::Get(path, v) || v.Count != 0) return -1;
			return CopyText(v.Text, out, size);
		};
		t.SetText = [](const char* path, const char* text) {
			if (!path || !text) return false;
			SettingValue v;
			v.Text = text;
			return GameSettings::Set(path, v);
		};
		t.Save = [](const char* path) { return path && GameOptions::Save(path); };
		t.Reset = [](const char* path) { return path && GameOptions::Reset(path); };
		t.ResetAll = [] { GameOptions::ResetAll(); };
		RegisterService("Lunex.Settings", &t);
	}

}
