#include "stpch.h"
#include "Core/Input.h"

#include "Core/Application.h"
#include <GLFW/glfw3.h>

#include <bitset>

namespace Lunex {
	namespace {
		std::bitset<512> s_SimKeys;
		std::bitset<8> s_SimButtons;
		bool s_SimCursor = false;
		float s_SimX = 0.0f, s_SimY = 0.0f;
	}

	void Input::SimulateKey(KeyCode key, bool down) { if (static_cast<size_t>(key) < s_SimKeys.size()) s_SimKeys[static_cast<size_t>(key)] = down; }
	void Input::SimulateMouseButton(MouseCode button, bool down) { if (static_cast<size_t>(button) < s_SimButtons.size()) s_SimButtons[static_cast<size_t>(button)] = down; }
	void Input::SimulateMousePosition(float x, float y) { s_SimCursor = true; s_SimX = x; s_SimY = y; }
	void Input::ClearSimulation() { s_SimKeys.reset(); s_SimButtons.reset(); s_SimCursor = false; }

	bool Input::IsKeyPressed(KeyCode key) {
		if (static_cast<size_t>(key) < s_SimKeys.size() && s_SimKeys[static_cast<size_t>(key)]) return true;
		auto window = static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		auto state = glfwGetKey(window, static_cast<int32_t>(key));
		return state == GLFW_PRESS || state == GLFW_REPEAT;
	}
	
	bool Input::IsMouseButtonPressed(MouseCode button) {
		if (static_cast<size_t>(button) < s_SimButtons.size() && s_SimButtons[static_cast<size_t>(button)]) return true;
		auto window = static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		auto state = glfwGetMouseButton(window, static_cast<int32_t>(button));
		return state == GLFW_PRESS;
	}
	
	std::pair<float, float> Input::GetMousePosition() {
		if (s_SimCursor) return { s_SimX, s_SimY };
		auto window = static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		double xpos, ypos;
		glfwGetCursorPos(window, &xpos, &ypos);
		
		return { (float)xpos, (float)ypos };
	}
	
	static bool s_CursorLocked = false;
	static bool s_DeltaKnown = false;
	static double s_LastX = 0.0, s_LastY = 0.0;
	static float s_DeltaX = 0.0f, s_DeltaY = 0.0f;
	static float s_WheelX = 0.0f, s_WheelY = 0.0f, s_WheelNextX = 0.0f, s_WheelNextY = 0.0f;
	static double s_LastFrame = 0.0;

	void Input::SetCursorLocked(bool locked) {
		if (s_CursorLocked == locked) return;
		auto window = static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		glfwSetInputMode(window, GLFW_CURSOR, locked ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
		if (glfwRawMouseMotionSupported()) glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, locked ? GLFW_TRUE : GLFW_FALSE);
		s_CursorLocked = locked;
		s_DeltaKnown = false;   // the cursor jumps: that is not movement
		s_WheelNextX = s_WheelNextY = 0.0f;   // what was turned in a menu is not for the game
	}

	bool Input::IsCursorLocked() { return s_CursorLocked; }

	std::pair<float, float> Input::GetMouseDelta() { return { s_DeltaX, s_DeltaY }; }

	std::pair<float, float> Input::GetMouseWheel() { return { s_WheelX, s_WheelY }; }
	void Input::AddMouseWheel(float x, float y) { s_WheelNextX += x; s_WheelNextY += y; }

	namespace {
		std::bitset<512> s_Keys, s_KeysBefore;
		std::bitset<8> s_Buttons, s_ButtonsBefore;
	}

	bool Input::WasKeyPressed(KeyCode key) { const auto k = static_cast<size_t>(key); return k < s_Keys.size() && s_Keys[k] && !s_KeysBefore[k]; }
	bool Input::WasKeyReleased(KeyCode key) { const auto k = static_cast<size_t>(key); return k < s_Keys.size() && !s_Keys[k] && s_KeysBefore[k]; }
	bool Input::WasMouseButtonPressed(MouseCode button) { const auto b = static_cast<size_t>(button); return b < s_Buttons.size() && s_Buttons[b] && !s_ButtonsBefore[b]; }
	bool Input::WasMouseButtonReleased(MouseCode button) { const auto b = static_cast<size_t>(button); return b < s_Buttons.size() && !s_Buttons[b] && s_ButtonsBefore[b]; }

	void Input::BeginFrame() {
		auto window = static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		double x = 0.0, y = 0.0;
		glfwGetCursorPos(window, &x, &y);
		if (s_SimCursor) { x = s_SimX; y = s_SimY; }
		s_DeltaX = s_DeltaKnown ? static_cast<float>(x - s_LastX) : 0.0f;
		s_DeltaY = s_DeltaKnown ? static_cast<float>(y - s_LastY) : 0.0f;
		s_LastX = x;
		s_LastY = y;
		s_DeltaKnown = true;

		// Turned while no game was running (editing, paused): dropped
		const double now = glfwGetTime();
		const bool running = now - s_LastFrame < 0.5;
		s_LastFrame = now;
		s_WheelX = running ? s_WheelNextX : 0.0f;
		s_WheelY = running ? s_WheelNextY : 0.0f;
		s_WheelNextX = s_WheelNextY = 0.0f;

		s_KeysBefore = s_Keys;
		s_ButtonsBefore = s_Buttons;
		for (int k = GLFW_KEY_SPACE; k <= GLFW_KEY_LAST; k++) s_Keys[static_cast<size_t>(k)] = IsKeyPressed(static_cast<KeyCode>(k));
		for (int b = 0; b <= GLFW_MOUSE_BUTTON_LAST; b++) s_Buttons[static_cast<size_t>(b)] = IsMouseButtonPressed(static_cast<MouseCode>(b));
		if (!running) { s_KeysBefore = s_Keys; s_ButtonsBefore = s_Buttons; }
	}

	float Input::GetMouseX() {
		auto [x, y] = GetMousePosition();
		return x;
	}
	
	float Input::GetMouseY()
	{
		auto [x, y] = GetMousePosition();
		return y;
	}
}