#pragma once

/**
 * @file ValueSlider.h
 * @brief Blender number field: drag to change, double-click to type.
 *
 * Bounded (max > min): the fill shows the value and follows the mouse (factor sliders).
 * Unbounded: dragging adds to the value (Shift: finer). The label sits on the left and
 * the value on the right; without a label the value is centered.
 * Used by the node canvases and by every panel that wants the same field.
 *
 * SliderFloat, SliderInt and Checkbox are the ones of ImGui (labels, formats, Ctrl+click to type) with
 * that same look. Panels use these, never the ones of ImGui.
 */

#include <imgui.h>

namespace Lunex::UI {

	bool ValueSlider(const char* id, const char* label, float* value, float min, float max, float width, bool isInt = false);

	bool SliderFloat(const char* label, float* value, float min, float max, const char* format = "%.3f", ImGuiSliderFlags flags = 0);
	bool SliderInt(const char* label, int* value, int min, int max, const char* format = "%d", ImGuiSliderFlags flags = 0);
	bool Checkbox(const char* label, bool* value);

}
