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
	};
}