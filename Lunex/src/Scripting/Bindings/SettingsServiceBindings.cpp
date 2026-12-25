#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scripting/Runtime/GameOptions.h"
#include "Scripting/Runtime/GameSettings.h"

// "Lunex.Settings": GameSettings (any option of the project settings by its path)

namespace Lunex::ScriptBindings {

	namespace {
		bool SetFor(const char* function, const char* path, const SettingValue& value) {
			if (GameSettings::Set(path, value)) return true;
			WarnCall(function, GameSettings::CanSet(path) ? "the value was not taken by the setting"
				: "there is no setting that can be changed called", path);
			return false;
		}
		// After a Save or a Reset that failed (a file that could not be written was said already)
		void WhyNot(const char* function, const char* path) {
			SettingValue value;
			if (!GameSettings::CanSet(path)) WarnCall(function, "there is no setting that can be changed called", path);
			else if (!GameSettings::Get(path, value)) WarnCall(function, "there is no value yet for", path);
		}
	}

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
			return SetFor("settings.SetFloat/SetInt/SetBool/SetVec3", path, v);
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
			return SetFor("settings.SetText", path, v);
		};
		t.Save = [](const char* path) {
			if (!path) return false;
			if (GameOptions::Save(path)) return true;
			WhyNot("settings.Save", path);
			return false;
		};
		t.Reset = [](const char* path) {
			if (!path) return false;
			if (GameOptions::Reset(path)) return true;
			WhyNot("settings.Reset", path);
			return false;
		};
		t.ResetAll = [] { GameOptions::ResetAll(); };
		RegisterService("Lunex.Settings", &t);
	}

}
