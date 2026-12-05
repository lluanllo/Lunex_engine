#include "stpch.h"
#include "ValueSlider.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Lunex::UI {

	namespace {
		ImU32 U32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }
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
		dl->AddRectFilled(p, q, U32(active ? ImVec4(0.27f, 0.27f, 0.27f, 1) : hovered ? ImVec4(0.40f, 0.40f, 0.40f, 1) : ImVec4(0.33f, 0.33f, 0.33f, 1)), 4.0f);
		if (bounded) {
			const float t = std::clamp((*value - min) / (max - min), 0.0f, 1.0f);
			if (t > 0.0f) {
				dl->PushClipRect(p, ImVec2(p.x + width * t, q.y), true);
				dl->AddRectFilled(p, q, U32(ImVec4(0.278f, 0.447f, 0.702f, 1.0f)), 4.0f);
				dl->PopClipRect();
			}
		}
		char buf[32];
		if (isInt) snprintf(buf, sizeof(buf), "%d", static_cast<int>(*value));
		else snprintf(buf, sizeof(buf), "%.3f", *value);
		const float textY = p.y + (h - ImGui::GetTextLineHeight()) * 0.5f;
		dl->PushClipRect(p, q, true);
		const float valueW = ImGui::CalcTextSize(buf).x;
		if (label && *label) {
			dl->AddText(ImVec2(p.x + 6, textY), U32(ImVec4(0.92f, 0.92f, 0.92f, 1)), label);
			dl->AddText(ImVec2(q.x - 6 - valueW, textY), U32(ImVec4(0.92f, 0.92f, 0.92f, 1)), buf);
		}
		else {
			dl->AddText(ImVec2(p.x + (width - valueW) * 0.5f, textY), U32(ImVec4(0.92f, 0.92f, 0.92f, 1)), buf);
		}
		dl->PopClipRect();
		return changed;
	}

}
