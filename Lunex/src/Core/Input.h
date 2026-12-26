#pragma once

#include "Core/Core.h"
#include "KeyCodes.h"
#include "MouseButtonCodes.h"

namespace Lunex {
	class   Input {		
		public:
			static bool IsKeyPressed(KeyCode key);
			
			static bool IsMouseButtonPressed(MouseCode button);
			static std::pair<float, float> GetMousePosition();
			static float GetMouseX();
			static float GetMouseY();

			// Cursor hidden and held by the window: the mouse only gives movement (first person cameras)
			static void SetCursorLocked(bool locked);
			static bool IsCursorLocked();
			// Movement of the mouse in pixels since the last frame of the game, y down. BeginFrame: once per frame, before anything reads it
			static std::pair<float, float> GetMouseDelta();
			static void BeginFrame();
			// Notches the wheel turned since the last frame of the game: x to the right, y away from the user (up). Fractions on touchpads
			static std::pair<float, float> GetMouseWheel();
			// Pressed or released since the last frame of the game (true for one frame). What was held when the game
			// started, or came back from a pause of the editor, does not count
			static bool WasKeyPressed(KeyCode key);
			static bool WasKeyReleased(KeyCode key);
			static bool WasMouseButtonPressed(MouseCode button);
			static bool WasMouseButtonReleased(MouseCode button);
			// From the window's scroll events (and from an automated UI test)
			static void AddMouseWheel(float x, float y);

			// Simulated input of an automated UI test, added to the real one (keys and buttons held,
			// the cursor in window pixels while it is set)
			static void SimulateKey(KeyCode key, bool down);
			static void SimulateMouseButton(MouseCode button, bool down);
			static void SimulateMousePosition(float x, float y);
			static void ClearSimulation();
	};
}