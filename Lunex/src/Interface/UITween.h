#pragma once

/**
 * @file UITween.h
 * @brief Easing curves and the animations of interface elements started from code
 * (ui.Animate("Menu", "Opacity", 1.0f, 0.3f)).
 */

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {

	enum class UIEase { Linear = 0, In, Out, InOut, BackOut, ElasticOut, BounceOut };
	const std::vector<std::string>& UIEaseNames();
	float Ease(UIEase ease, float t);
	UIEase UIEaseByName(const std::string& name);   // "BackOut", "Back Out"; Out when unknown

	struct UITween {
		uint64_t Element = 0;       // entity
		std::string Property;       // X, Y, Width, Height, Opacity, Scale, Rotation, OffsetX, OffsetY, Value
		float From = 0.0f, To = 0.0f;
		float Duration = 0.3f, Delay = 0.0f, Time = 0.0f;
		UIEase Curve = UIEase::Out;
		int Loops = 1;              // 0: forever
		bool PingPong = false;      // every second loop goes back

		// Moves on; `value` is what the property is now. False when it is over (value is the last one)
		bool Advance(float dt, float& value);
	};
}
