#pragma once

/**
 * @file ValueSlider.h
 * @brief Blender number field: drag to change, double-click to type.
 *
 * Bounded (max > min): the fill shows the value and follows the mouse (factor sliders).
 * Unbounded: dragging adds to the value (Shift: finer). The label sits on the left and
 * the value on the right; without a label the value is centered.
 * Used by the node canvases and by every panel that wants the same field.
 */

namespace Lunex::UI {

	bool ValueSlider(const char* id, const char* label, float* value, float min, float max, float width, bool isInt = false);

}
