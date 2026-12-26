#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

#include "Input/Gamepad.h"
#include "Interface/UIText.h"
#include "Scene/Systems/UISystem.h"

// "Lunex.Interface": variables, animation, focus and translations; "Lunex.Gamepad"

namespace Lunex::ScriptBindings {

	namespace {
		UIElementComponent* ElementOf(const char* name) { return name && CurrentScene() ? UISystem::Find(*CurrentScene(), name) : nullptr; }
		constexpr const char* kNoElement = "there is no interface element called";
		UIElementComponent* ElementFor(const char* name, const char* function) {
			UIElementComponent* u = ElementOf(name);
			if (!u && name && CurrentScene()) WarnCall(function, kNoElement, name);
			return u;
		}
	}

	void BindInterfaceService() {
		static InterfaceService t{};
		t.Size = sizeof(InterfaceService);
		t.SetNumber = [](const char* name, double v) { if (name) UIData::Set(name, v); };
		t.SetText = [](const char* name, const char* text) { if (name && text) UIData::Set(name, std::string(text)); };
		t.GetNumber = [](const char* name, double fallback) { return name ? UIData::Number(name, fallback) : fallback; };
		t.GetText = [](const char* name, char* out, int size) { return CopyText(name ? UIData::Text(name) : std::string(), out, size); };
		t.Animate = [](const char* e, const char* property, float to, float seconds, const char* ease, float delay, int loops, bool pingPong) {
			if (!e || !property || !CurrentScene()) return false;
			if (UISystem::Animate(*CurrentScene(), e, property, to, seconds, UIEaseByName(ease ? ease : "Out"), delay, loops, pingPong)) return true;
			if (ElementFor(e, "ui.Animate")) WarnCall("ui.Animate", "there is no property that can be animated called", property);
			return false;
		};
		t.StopAnimations = [](const char* e, const char* property) {
			if (ElementFor(e, "ui.StopAnimations")) UISystem::StopAnimations(*CurrentScene(), e, property ? property : "");
		};
		t.IsAnimating = [](const char* e) { return e && CurrentScene() && UISystem::IsAnimating(*CurrentScene(), e); };
		t.Focus = [](const char* e) {
			if (!CurrentScene()) return;
			if (e && *e) ElementFor(e, "ui.Focus");   // (empty: no focus)
			UISystem::Focus(*CurrentScene(), e ? e : "");
		};
		t.GetFocused = [](char* out, int size) { return CopyText(CurrentScene() ? UISystem::Focused(*CurrentScene()) : std::string(), out, size); };
		t.IsTyping = [] { return UISystem::IsTyping(); };
		t.WasSubmitted = [](const char* e) { auto* u = ElementOf(e); return u && u->Submitted; };
		t.IsPressed = [](const char* e) { auto* u = ElementOf(e); return u && u->Pressed; };
		t.GetDropped = [](const char* e, char* out, int size) { auto* u = ElementOf(e); return CopyText(u ? u->Dropped : std::string(), out, size); };
		t.GetSelected = [](const char* e) { auto* u = ElementOf(e); return u ? u->Selected : 0; };
		t.SetSelected = [](const char* e, int option) { if (auto* u = ElementFor(e, "ui.SetSelected")) u->Selected = option; };
		t.SetOptions = [](const char* e, const char* options) { if (auto* u = ElementFor(e, "ui.SetOptions"); u && options) u->Options = options; };
		t.SetImage = [](const char* e, const char* path) { if (auto* u = ElementFor(e, "ui.SetImage"); u && path) u->ImagePath = path; };
		t.SetLanguage = [](const char* code) {
			if (!code) return false;
			if (Localization::SetLanguage(code)) return true;
			WarnCall("ui.SetLanguage", "there is no language called", code);
			return false;
		};
		t.GetLanguage = [](char* out, int size) { return CopyText(Localization::Language(), out, size); };
		t.LanguageCount = [] { return static_cast<int>(Localization::Languages().size()); };
		t.GetLanguageName = [](int i, char* out, int size) {
			const auto& list = Localization::Languages();
			return CopyText(i >= 0 && i < static_cast<int>(list.size()) ? list[static_cast<size_t>(i)] : std::string(), out, size);
		};
		t.Translate = [](const char* key, char* out, int size) { return CopyText(key ? UIData::Format(Localization::Get(key)) : std::string(), out, size); };
		RegisterService("Lunex.Interface", &t);

		static GamepadService g{};
		g.Size = sizeof(GamepadService);
		g.IsConnected = [](int pad) { return Gamepad::IsConnected(pad); };
		g.IsDown = [](int button, int pad) { return button >= 0 && Gamepad::IsDown(static_cast<GamepadButton>(button), pad); };
		g.GetAxis = [](int axis, int pad) { return Gamepad::Axis(static_cast<GamepadAxis>(axis), pad); };
		RegisterService("Lunex.Gamepad", &g);
	}

}
