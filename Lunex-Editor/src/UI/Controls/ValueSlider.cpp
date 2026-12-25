#include "stpch.h"
#include "ValueSlider.h"

#include "UI/UICore.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Lunex::UI {

	namespace {
		// The field of every slider: a sunk track, filled with the accent up to `t` (0..1)
		void DrawField(ImVec2 p, ImVec2 q, float t, bool hovered, bool active) {
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const float rounding = ImGui::GetStyle().FrameRounding;
			dl->AddRectFilled(p, q, (hovered || active ? Colors::BgHover() : Colors::BgLight()).ToImU32(), rounding);
			if (t > 0.0f) {
				dl->PushClipRect(p, ImVec2(p.x + (q.x - p.x) * std::min(t, 1.0f), q.y), true);
				dl->AddRectFilled(p, q, Colors::Primary().WithAlpha(active ? 0.75f : hovered ? 0.62f : 0.50f).ToImU32(), rounding);
				dl->PopClipRect();
			}
			dl->AddRect(p, q, (active ? Colors::Primary() : Colors::BorderLight()).ToImU32(), rounding);
		}

		float Fraction(float value, float min, float max, ImGuiSliderFlags flags) {
			if (max <= min) return 0.0f;
			if ((flags & ImGuiSliderFlags_Logarithmic) && min > 0.0f) return std::log(std::max(value, min) / min) / std::log(max / min);
			return std::clamp((value - min) / (max - min), 0.0f, 1.0f);
		}

		// The slider of ImGui, over our field instead of its frame and its grab
		template<typename Slider>
		bool OverField(const char* label, float t, Slider&& slider) {
			const ImGuiID id = ImGui::GetID(label);
			const bool typing = ImGui::TempInputIsActive(id);
			if (!typing) {
				const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + ImGui::CalcItemWidth(), p.y + ImGui::GetFrameHeight());
				DrawField(p, q, t, ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(p, q), ImGui::GetActiveID() == id);
				for (ImGuiCol c : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive })
					ImGui::PushStyleColor(c, ImVec4(0, 0, 0, 0));
			}
			const bool changed = slider();
			if (!typing) ImGui::PopStyleColor(5);
			return changed;
		}
	}

	bool SliderFloat(const char* label, float* value, float min, float max, const char* format, ImGuiSliderFlags flags) {
		return OverField(label, Fraction(*value, min, max, flags), [&] { return ImGui::SliderFloat(label, value, min, max, format, flags); });
	}

	bool SliderInt(const char* label, int* value, int min, int max, const char* format, ImGuiSliderFlags flags) {
		return OverField(label, Fraction(static_cast<float>(*value), static_cast<float>(min), static_cast<float>(max), flags),
			[&] { return ImGui::SliderInt(label, value, min, max, format, flags); });
	}

	bool Checkbox(const char* label, bool* value) {
		// With an edge: an empty box is as dark as what is behind it
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
		ImGui::PushStyleColor(ImGuiCol_Border, Colors::BorderLight().Lighter(0.10f).ToImVec4());
		const bool changed = ImGui::Checkbox(label, value);
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
		return changed;
	}

	bool ValueSlider(const char* id, const char* label, float* value, float min, float max, float width, bool isInt) {
		static ImGuiID s_EditingID = 0;
		static int s_EditFrames = 0;
		const ImGuiID gid = ImGui::GetID(id);
		const float h = ImGui::GetFrameHeight();
		bool changed = false;

		// Double-click: type a value
		if (s_EditingID == gid) {
			ImGui::SetNextItemWidth(width);
			if (s_EditFrames++ == 0) ImGui::SetKeyboardFocusHere();
			changed = ImGui::InputFloat(id, value, 0.0f, 0.0f, isInt ? "%.0f" : "%.3f", ImGuiInputTextFlags_AutoSelectAll);
			if (s_EditFrames > 2 && !ImGui::IsItemActive()) s_EditingID = 0;
			return changed;
		}

		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton(id, ImVec2(width, h));
		const bool hovered = ImGui::IsItemHovered();
		const bool active = ImGui::IsItemActive();
		const bool bounded = max > min;
		ImGuiIO& io = ImGui::GetIO();

		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { s_EditingID = gid; s_EditFrames = 0; }
		else if (active) {
			float v = *value;
			if (bounded) {
				// Factor sliders: the value follows the mouse (Blender)
				const float t = std::clamp((ImGui::GetMousePos().x - p.x) / std::max(width, 1.0f), 0.0f, 1.0f);
				if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) || ImGui::IsItemActivated()) v = min + t * (max - min);
			}
			else if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
				const float speed = (io.KeyShift ? 0.001f : 0.01f) * std::max(1.0f, std::abs(*value) * 0.25f);
				v += io.MouseDelta.x * speed;
			}
			if (isInt) v = std::round(v);
			if (v != *value) { *value = v; changed = true; }
		}

		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 q(p.x + width, p.y + h);
		DrawField(p, q, bounded ? Fraction(*value, min, max, 0) : 0.0f, hovered, active);
		const ImU32 text = Colors::TextPrimary().ToImU32();
		char buf[32];
		if (isInt) snprintf(buf, sizeof(buf), "%d", static_cast<int>(*value));
		else snprintf(buf, sizeof(buf), "%.3f", *value);
		const float textY = p.y + (h - ImGui::GetTextLineHeight()) * 0.5f;
		dl->PushClipRect(p, q, true);
		const float valueW = ImGui::CalcTextSize(buf).x;
		if (label && *label) {
			dl->AddText(ImVec2(p.x + 6, textY), text, label);
			dl->AddText(ImVec2(q.x - 6 - valueW, textY), text, buf);
		}
		else {
			dl->AddText(ImVec2(p.x + (width - valueW) * 0.5f, textY), text, buf);
		}
		dl->PopClipRect();
		return changed;
	}

}
