#include "stpch.h"
#include "Input/Gamepad.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kDeadZone = 0.18f;
		bool s_Simulated = false;
		bool s_SimButtons[static_cast<size_t>(GamepadButton::Count)] = {};
		float s_SimAxes[static_cast<size_t>(GamepadAxis::Count)] = {};

		bool Read(int pad, GLFWgamepadstate& state) {
			if (pad == Gamepad::kAny) {
				for (int i = 0; i < Gamepad::kMax; i++) if (glfwJoystickIsGamepad(GLFW_JOYSTICK_1 + i) && glfwGetGamepadState(GLFW_JOYSTICK_1 + i, &state)) return true;
				return false;
			}
			return pad >= 0 && pad < Gamepad::kMax && glfwJoystickIsGamepad(GLFW_JOYSTICK_1 + pad) && glfwGetGamepadState(GLFW_JOYSTICK_1 + pad, &state);
		}
	}

	bool Gamepad::IsConnected(int pad) { GLFWgamepadstate s; return (s_Simulated && pad <= 0) || Read(pad, s); }

	std::string Gamepad::Name(int pad) {
		for (int i = pad == kAny ? 0 : pad; i < (pad == kAny ? kMax : pad + 1); i++)
			if (i >= 0 && i < kMax && glfwJoystickIsGamepad(GLFW_JOYSTICK_1 + i)) if (const char* name = glfwGetGamepadName(GLFW_JOYSTICK_1 + i)) return name;
		return {};
	}

	bool Gamepad::IsDown(GamepadButton button, int pad) {
		const size_t i = static_cast<size_t>(button);
		if (i >= static_cast<size_t>(GamepadButton::Count)) return false;
		if (pad <= 0 && s_SimButtons[i]) return true;
		GLFWgamepadstate s;
		return Read(pad, s) && s.buttons[i] == GLFW_PRESS;
	}

	glm::vec2 Gamepad::Stick(bool right, int pad) {
		const size_t x = right ? GLFW_GAMEPAD_AXIS_RIGHT_X : GLFW_GAMEPAD_AXIS_LEFT_X;
		GLFWgamepadstate s;
		glm::vec2 v(0.0f);
		if (pad <= 0 && s_Simulated) v = { s_SimAxes[x], s_SimAxes[x + 1] };
		if (glm::dot(v, v) == 0.0f && Read(pad, s)) v = { s.axes[x], -s.axes[x + 1] };
		// Round dead zone, and from there on starting at 0
		const float length = glm::length(v);
		if (length <= kDeadZone) return glm::vec2(0.0f);
		return v / length * std::min((length - kDeadZone) / (1.0f - kDeadZone), 1.0f);
	}

	float Gamepad::Axis(GamepadAxis axis, int pad) {
		switch (axis) {
			case GamepadAxis::LeftX: return Stick(false, pad).x;
			case GamepadAxis::LeftY: return Stick(false, pad).y;
			case GamepadAxis::RightX: return Stick(true, pad).x;
			case GamepadAxis::RightY: return Stick(true, pad).y;
			case GamepadAxis::LeftTrigger:
			case GamepadAxis::RightTrigger: {
				const size_t i = static_cast<size_t>(axis);
				GLFWgamepadstate s;
				const float real = Read(pad, s) ? s.axes[i] * 0.5f + 0.5f : 0.0f;
				return std::max(real, pad <= 0 ? s_SimAxes[i] : 0.0f);
			}
			default: return 0.0f;
		}
	}

	const std::vector<std::string>& Gamepad::ButtonNames() {
		static const std::vector<std::string> names = { "A", "B", "X", "Y", "Left Bumper", "Right Bumper", "Back", "Start", "Guide", "Left Stick", "Right Stick", "Up", "Right", "Down", "Left" };
		return names;
	}

	const std::vector<std::string>& Gamepad::AxisNames() {
		static const std::vector<std::string> names = { "Left X", "Left Y", "Right X", "Right Y", "Left Trigger", "Right Trigger" };
		return names;
	}

	void Gamepad::Simulate(GamepadButton button, bool down) { s_Simulated = true; s_SimButtons[static_cast<size_t>(button)] = down; }
	void Gamepad::Simulate(GamepadAxis axis, float value) { s_Simulated = true; s_SimAxes[static_cast<size_t>(axis)] = value; }
	void Gamepad::ClearSimulation() {
		s_Simulated = false;
		std::fill(std::begin(s_SimButtons), std::end(s_SimButtons), false);
		std::fill(std::begin(s_SimAxes), std::end(s_SimAxes), 0.0f);
	}
}
