#pragma once

/**
 * @file Gamepad.h
 * @brief Gamepads with the layout of an Xbox one (GLFW maps the known models to it).
 */

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Lunex {

	enum class GamepadButton { A = 0, B, X, Y, LeftBumper, RightBumper, Back, Start, Guide, LeftStick, RightStick, Up, Right, Down, Left, Count };
	enum class GamepadAxis { LeftX = 0, LeftY, RightX, RightY, LeftTrigger, RightTrigger, Count };

	class Gamepad {
	public:
		static constexpr int kAny = -1;   // the first one connected
		static constexpr int kMax = 4;

		static bool IsConnected(int pad = kAny);
		static std::string Name(int pad = kAny);
		static bool IsDown(GamepadButton button, int pad = kAny);
		// Sticks -1..1 (up and right are positive) without the noise of their center, triggers 0..1
		static float Axis(GamepadAxis axis, int pad = kAny);
		static glm::vec2 Stick(bool right = false, int pad = kAny);

		static const std::vector<std::string>& ButtonNames();
		static const std::vector<std::string>& AxisNames();

		// Automated UI tests: a pad of its own, added to the real ones
		static void Simulate(GamepadButton button, bool down);
		static void Simulate(GamepadAxis axis, float value);
		static void ClearSimulation();
	};
}
