#include "stpch.h"
#include "ImGuiKeyCodes.h"

namespace Lunex::UI {

	namespace {
		struct KeyPair { ImGuiKey Gui; KeyCode Engine; };

		constexpr KeyPair kKeys[] = {
			{ ImGuiKey_Space, Key::Space },
			{ ImGuiKey_Apostrophe, Key::Apostrophe },
			{ ImGuiKey_Comma, Key::Comma },
			{ ImGuiKey_Minus, Key::Minus },
			{ ImGuiKey_Period, Key::Period },
			{ ImGuiKey_Slash, Key::Slash },
			{ ImGuiKey_Semicolon, Key::Semicolon },
			{ ImGuiKey_Equal, Key::Equal },
			{ ImGuiKey_LeftBracket, Key::LeftBracket },
			{ ImGuiKey_Backslash, Key::Backslash },
			{ ImGuiKey_RightBracket, Key::RightBracket },
			{ ImGuiKey_GraveAccent, Key::GraveAccent },
			{ ImGuiKey_0, Key::D0 },
			{ ImGuiKey_1, Key::D1 },
			{ ImGuiKey_2, Key::D2 },
			{ ImGuiKey_3, Key::D3 },
			{ ImGuiKey_4, Key::D4 },
			{ ImGuiKey_5, Key::D5 },
			{ ImGuiKey_6, Key::D6 },
			{ ImGuiKey_7, Key::D7 },
			{ ImGuiKey_8, Key::D8 },
			{ ImGuiKey_9, Key::D9 },
			{ ImGuiKey_A, Key::A },
			{ ImGuiKey_B, Key::B },
			{ ImGuiKey_C, Key::C },
			{ ImGuiKey_D, Key::D },
			{ ImGuiKey_E, Key::E },
			{ ImGuiKey_F, Key::F },
			{ ImGuiKey_G, Key::G },
			{ ImGuiKey_H, Key::H },
			{ ImGuiKey_I, Key::I },
			{ ImGuiKey_J, Key::J },
			{ ImGuiKey_K, Key::K },
			{ ImGuiKey_L, Key::L },
			{ ImGuiKey_M, Key::M },
			{ ImGuiKey_N, Key::N },
			{ ImGuiKey_O, Key::O },
			{ ImGuiKey_P, Key::P },
			{ ImGuiKey_Q, Key::Q },
			{ ImGuiKey_R, Key::R },
			{ ImGuiKey_S, Key::S },
			{ ImGuiKey_T, Key::T },
			{ ImGuiKey_U, Key::U },
			{ ImGuiKey_V, Key::V },
			{ ImGuiKey_W, Key::W },
			{ ImGuiKey_X, Key::X },
			{ ImGuiKey_Y, Key::Y },
			{ ImGuiKey_Z, Key::Z },
			{ ImGuiKey_F1, Key::F1 },
			{ ImGuiKey_F2, Key::F2 },
			{ ImGuiKey_F3, Key::F3 },
			{ ImGuiKey_F4, Key::F4 },
			{ ImGuiKey_F5, Key::F5 },
			{ ImGuiKey_F6, Key::F6 },
			{ ImGuiKey_F7, Key::F7 },
			{ ImGuiKey_F8, Key::F8 },
			{ ImGuiKey_F9, Key::F9 },
			{ ImGuiKey_F10, Key::F10 },
			{ ImGuiKey_F11, Key::F11 },
			{ ImGuiKey_F12, Key::F12 },
			{ ImGuiKey_Escape, Key::Escape },
			{ ImGuiKey_Enter, Key::Enter },
			{ ImGuiKey_Tab, Key::Tab },
			{ ImGuiKey_Backspace, Key::Backspace },
			{ ImGuiKey_Insert, Key::Insert },
			{ ImGuiKey_Delete, Key::Delete },
			{ ImGuiKey_RightArrow, Key::Right },
			{ ImGuiKey_LeftArrow, Key::Left },
			{ ImGuiKey_DownArrow, Key::Down },
			{ ImGuiKey_UpArrow, Key::Up },
			{ ImGuiKey_PageUp, Key::PageUp },
			{ ImGuiKey_PageDown, Key::PageDown },
			{ ImGuiKey_Home, Key::Home },
			{ ImGuiKey_End, Key::End },
			{ ImGuiKey_Keypad0, Key::KP0 },
			{ ImGuiKey_Keypad1, Key::KP1 },
			{ ImGuiKey_Keypad2, Key::KP2 },
			{ ImGuiKey_Keypad3, Key::KP3 },
			{ ImGuiKey_Keypad4, Key::KP4 },
			{ ImGuiKey_Keypad5, Key::KP5 },
			{ ImGuiKey_Keypad6, Key::KP6 },
			{ ImGuiKey_Keypad7, Key::KP7 },
			{ ImGuiKey_Keypad8, Key::KP8 },
			{ ImGuiKey_Keypad9, Key::KP9 },
			{ ImGuiKey_KeypadDecimal, Key::KPDecimal },
			{ ImGuiKey_KeypadDivide, Key::KPDivide },
			{ ImGuiKey_KeypadMultiply, Key::KPMultiply },
			{ ImGuiKey_KeypadSubtract, Key::KPSubtract },
			{ ImGuiKey_KeypadAdd, Key::KPAdd },
			{ ImGuiKey_KeypadEnter, Key::KPEnter },
			{ ImGuiKey_KeypadEqual, Key::KPEqual },
			{ ImGuiKey_LeftShift, Key::LeftShift },
			{ ImGuiKey_LeftCtrl, Key::LeftControl },
			{ ImGuiKey_LeftAlt, Key::LeftAlt },
			{ ImGuiKey_LeftSuper, Key::LeftSuper },
			{ ImGuiKey_RightShift, Key::RightShift },
			{ ImGuiKey_RightCtrl, Key::RightControl },
			{ ImGuiKey_RightAlt, Key::RightAlt },
			{ ImGuiKey_RightSuper, Key::RightSuper },
		};
	}

	std::optional<KeyCode> ToKeyCode(ImGuiKey key) {
		for (const KeyPair& pair : kKeys) if (pair.Gui == key) return pair.Engine;
		return std::nullopt;
	}

	ImGuiKey ToImGuiKey(KeyCode key) {
		for (const KeyPair& pair : kKeys) if (pair.Engine == key) return pair.Gui;
		return ImGuiKey_None;
	}

	bool IsModifierKey(ImGuiKey key) {
		return key == ImGuiKey_LeftCtrl || key == ImGuiKey_RightCtrl || key == ImGuiKey_LeftShift || key == ImGuiKey_RightShift ||
			key == ImGuiKey_LeftAlt || key == ImGuiKey_RightAlt || key == ImGuiKey_LeftSuper || key == ImGuiKey_RightSuper;
	}

	uint8_t HeldModifiers() {
		const ImGuiIO& io = ImGui::GetIO();
		uint8_t modifiers = KeyModifiers::None;
		if (io.KeyCtrl) modifiers |= KeyModifiers::Ctrl;
		if (io.KeyShift) modifiers |= KeyModifiers::Shift;
		if (io.KeyAlt) modifiers |= KeyModifiers::Alt;
		if (io.KeySuper) modifiers |= KeyModifiers::Super;
		return modifiers;
	}

}
