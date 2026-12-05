#pragma once

/**
 * @file ImGuiKeyCodes.h
 * @brief Engine key codes (Core/KeyCodes.h) and ImGui keys, both ways, and the modifiers ImGui
 * sees held, as the engine's KeyModifiers bits.
 */

#include "Core/KeyCodes.h"
#include "Input/KeyBinding.h"

#include <imgui.h>

#include <cstdint>
#include <optional>

namespace Lunex::UI {

	std::optional<KeyCode> ToKeyCode(ImGuiKey key);
	ImGuiKey ToImGuiKey(KeyCode key);   // ImGuiKey_None when ImGui has no such key
	bool IsModifierKey(ImGuiKey key);
	uint8_t HeldModifiers();

}
