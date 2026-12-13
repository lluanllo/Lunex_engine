#include "stpch.h"
#include "ScriptBindings.h"
#include "Core/Input.h"

// Keyboard and mouse

namespace Lunex::ScriptBindings {

	void BindInput(EngineContext& context) {
		// === INPUT SYSTEM ===
		context.IsKeyPressed = [](int keyCode) -> bool {
			return Input::IsKeyPressed(static_cast<KeyCode>(keyCode));
		};

		context.IsKeyDown = [](int keyCode) -> bool {
			return Input::IsKeyPressed(static_cast<KeyCode>(keyCode));
		};

		context.IsKeyReleased = [](int keyCode) -> bool {
			return !Input::IsKeyPressed(static_cast<KeyCode>(keyCode));
		};

		context.IsMouseButtonPressed = [](int button) -> bool {
			return Input::IsMouseButtonPressed(static_cast<MouseCode>(button));
		};

		context.IsMouseButtonDown = [](int button) -> bool {
			return Input::IsMouseButtonPressed(static_cast<MouseCode>(button));
		};

		context.IsMouseButtonReleased = [](int button) -> bool {
			return !Input::IsMouseButtonPressed(static_cast<MouseCode>(button));
		};

		context.GetMousePosition = [](float* outX, float* outY) {
			if (!outX || !outY) return;
			auto pos = Input::GetMousePosition();
			*outX = pos.first;
			*outY = pos.second;
		};

		context.GetMouseX = []() -> float {
			return Input::GetMouseX();
		};

		context.GetMouseY = []() -> float {
			return Input::GetMouseY();
		};

	}

}
