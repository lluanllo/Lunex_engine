#include "stpch.h"
#include "Shortcuts.h"

#include "UI/Input/ImGuiKeyCodes.h"
#include "Input/InputManager.h"

#include <imgui.h>
#include <imgui_internal.h>

namespace Lunex::Shortcuts {

	void Activate(const std::string& scope) {
		InputManager::Get().ActivateScope(scope);
	}

	void ActivateIfFocused(const std::string& scope) {
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) Activate(scope);
	}

	bool Pressed(const std::string& actionName, bool repeat) {
		if (ImGui::GetIO().WantTextInput) return false;
		InputManager& input = InputManager::Get();
		const Action* action = input.FindAction(actionName);
		if (!action) return false;
		const uint8_t held = UI::HeldModifiers();
		for (const KeyBinding& binding : input.GetKeyMap().GetBindingsFor(actionName)) {
			if (binding.Modifiers != held) continue;
			const ImGuiKey key = UI::ToImGuiKey(binding.Key);
			if (key == ImGuiKey_None) continue;
			// Raw key state: ImGui keyboard navigation may own keys like Tab, Home or Period
			const ImGuiKeyData* data = ImGui::GetKeyData(key);
			const bool down = data && data->Down && data->DownDuration == 0.0f;
			if (!down && !(repeat && ImGui::IsKeyPressed(key, true))) continue;
			if (input.CanTrigger(*action, binding.Key, binding.Modifiers)) return true;
		}
		return false;
	}

	std::string Label(const std::string& action) {
		const auto bindings = InputManager::Get().GetKeyMap().GetBindingsFor(action);
		return bindings.empty() ? std::string() : bindings.front().ToString();
	}

}
