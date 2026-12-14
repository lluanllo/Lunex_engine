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

	void Input::SetCursorLocked(bool locked) {
		if (s_CursorLocked == locked) return;
		auto window = static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		glfwSetInputMode(window, GLFW_CURSOR, locked ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
		if (glfwRawMouseMotionSupported()) glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, locked ? GLFW_TRUE : GLFW_FALSE);
		s_CursorLocked = locked;
		s_DeltaKnown = false;   // the cursor jumps: that is not movement
	}

	bool Input::IsCursorLocked() { return s_CursorLocked; }

	std::pair<float, float> Input::GetMouseDelta() { return { s_DeltaX, s_DeltaY }; }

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