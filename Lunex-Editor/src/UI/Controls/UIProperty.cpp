/**
 * @file UIProperty.cpp
 * @brief Property Grid UI Components Implementation
 */

#include "stpch.h"
#include "UIProperty.h"
#include "UI/Controls/ValueSlider.h"
#include "UIText.h"
#include "UIInput.h"

#include <algorithm>
#include <cmath>

namespace Lunex::UI {

	namespace {
		// A coordinate in a narrow field: fewer decimals as it grows, none that are zero. It is only what is
		// shown: the value keeps its own (a format such as %.3g would round 1234.5 to 1230 when dragged)
		std::string ShortNumber(float value) {
			char text[48];
			const float size = std::abs(value);
			snprintf(text, sizeof(text), size < 100.0f ? "%.3f" : size < 1000.0f ? "%.2f" : "%.1f", value);
			std::string number = text;
			if (number.find('.') != std::string::npos) {
				number.erase(number.find_last_not_of('0') + 1);
				if (number.back() == '.') number.pop_back();
			}
			return number == "-0" ? "0" : number;
		}

		// Drag field with a colored axis mark; double-click on the mark resets it
		bool AxisField(const char* id, const char* axis, float& value, float resetValue, float width, const Color& color) {
			ImGui::PushID(id);
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const float h = ImGui::GetFrameHeight(), mark = 18.0f;
			bool changed = false;
			ImDrawList* dl = ImGui::GetWindowDrawList();
			if (ImGui::InvisibleButton("##axis", ImVec2(mark, h))) { changed = value != resetValue; value = resetValue; }
			const bool hov = ImGui::IsItemHovered();
			if (hov) ImGui::SetTooltip("Reset");
			const ImVec4 c = ToImVec4(color);
			dl->AddRectFilled(p, ImVec2(p.x + mark, p.y + h), ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, hov ? 0.55f : 0.28f)), 4.0f, ImDrawFlags_RoundCornersLeft);
			const ImVec2 ts = ImGui::CalcTextSize(axis);
			dl->AddText(ImVec2(p.x + (mark - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), ImGui::ColorConvertFloat4ToU32(ImVec4(c.x * 0.5f + 0.5f, c.y * 0.5f + 0.5f, c.z * 0.5f + 0.5f, 1.0f)), axis);
			ImGui::SameLine(0.0f, 0.0f);
			ImGui::SetNextItemWidth(std::max(20.0f, width - mark));
			if (ImGui::DragFloat("##v", &value, 0.05f, 0.0f, 0.0f, ShortNumber(value).c_str(), ImGuiSliderFlags_NoRoundToFormat)) changed = true;
			ImGui::PopID();
			return changed;
		}
	}

	bool Vec3Control(const std::string& label, glm::vec3& values, float resetValue, float) {
		ScopedID scopedID(label);
		BeginPropertyRow(label);
		const float gap = 4.0f, w = std::floor((ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f);
		bool changed = AxisField("x", "X", values.x, resetValue, w, Colors::AxisX());
		ImGui::SameLine(0.0f, gap);
		changed |= AxisField("y", "Y", values.y, resetValue, w, Colors::AxisY());
		ImGui::SameLine(0.0f, gap);
		changed |= AxisField("z", "Z", values.z, resetValue, w, Colors::AxisZ());
		EndPropertyRow();
		return changed;
	}

	bool Vec2Control(const std::string& label, glm::vec2& values, float resetValue, float) {
		ScopedID scopedID(label);
		BeginPropertyRow(label);
		const float gap = 4.0f, w = std::floor((ImGui::GetContentRegionAvail().x - gap) / 2.0f);
		bool changed = AxisField("x", "X", values.x, resetValue, w, Colors::AxisX());
		ImGui::SameLine(0.0f, gap);
		changed |= AxisField("y", "Y", values.y, resetValue, w, Colors::AxisY());
		EndPropertyRow();
		return changed;
	}

	namespace { bool s_SplitLayout = false; }

	void SetPropertySplitLayout(bool enabled) { s_SplitLayout = enabled; }

	void BeginPropertyRow(const std::string& label, const char* tooltip) {
		// "Name##id" -> show only "Name"
		const size_t hidden = label.find("##");
		const std::string shown = hidden == std::string::npos ? label : label.substr(0, hidden);
		// Hovered row
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float avail = ImGui::GetContentRegionAvail().x, h = ImGui::GetFrameHeight();
		if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && !ImGui::IsAnyItemActive() &&
			ImGui::IsMouseHoveringRect(ImVec2(p.x - 6.0f, p.y - 2.0f), ImVec2(p.x + avail + 6.0f, p.y + h + 2.0f)))
			ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x - 6.0f, p.y - 2.0f), ImVec2(p.x + avail + 6.0f, p.y + h + 2.0f), IM_COL32(255, 255, 255, 8), 4.0f);

		ImGui::Columns(2, nullptr, false);
		const float column = s_SplitLayout ? std::max(120.0f, avail * 0.45f) : std::clamp(avail * 0.36f, 84.0f, 220.0f);
		ImGui::SetColumnWidth(0, column);
		float textW = ImGui::CalcTextSize(shown.c_str()).x;
		// Long names are cut with an ellipsis; the tooltip has the whole one
		std::string text = shown;
		const float room = column - 14.0f;
		if (textW > room) {
			while (text.size() > 1 && ImGui::CalcTextSize((text + "...").c_str()).x > room) text.pop_back();
			text += "...";
			textW = ImGui::CalcTextSize(text.c_str()).x;
		}
		if (s_SplitLayout) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, column - textW - 12.0f));   // Blender property split
		Label(text, text != shown ? (tooltip ? tooltip : shown.c_str()) : tooltip);
		ImGui::NextColumn();
	}
	
	void EndPropertyRow() {
		ImGui::Columns(1);
	}
	
	bool PropertyFloat(const std::string& label, float& value, float speed, float min, float max, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		ScopedColor colors({
			{ImGuiCol_FrameBgActive, Colors::BgHover()}
		});
		ImGui::SetNextItemWidth(-1);
		bool changed = ImGui::DragFloat(("##" + label).c_str(), &value, speed, min, max, "%.2f");
		EndPropertyRow();
		return changed;
	}
	
	bool PropertyInt(const std::string& label, int& value, float speed, int min, int max, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		ScopedColor colors({
			{ImGuiCol_FrameBgActive, Colors::BgHover()}
		});
		ImGui::SetNextItemWidth(-1);
		bool changed = ImGui::DragInt(("##" + label).c_str(), &value, speed, min, max, "%d", ImGuiSliderFlags_AlwaysClamp);
		EndPropertyRow();
		return changed;
	}

	bool PropertySlider(const std::string& label, float& value, float min, float max, const char* format, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		ScopedColor colors({
			{ImGuiCol_FrameBgActive, Colors::BgHover()},
			{ImGuiCol_SliderGrab, Colors::Primary()},
			{ImGuiCol_SliderGrabActive, Colors::PrimaryHover()}
		});
		ImGui::SetNextItemWidth(-1);
		bool changed = UI::SliderFloat(("##" + label).c_str(), &value, min, max, format);
		EndPropertyRow();
		return changed;
	}
	
	bool PropertyColor(const std::string& label, Color3& color, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		ImGui::SetNextItemWidth(-1);
		bool changed = ImGui::ColorEdit3(("##" + label).c_str(), glm::value_ptr(color), ImGuiColorEditFlags_NoLabel);
		EndPropertyRow();
		return changed;
	}
	
	bool PropertyColor4(const std::string& label, Color& color, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		ImGui::SetNextItemWidth(-1);
		bool changed = ImGui::ColorEdit4(("##" + label).c_str(), color.data(), ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_AlphaBar);
		EndPropertyRow();
		return changed;
	}
	
	bool PropertyCheckbox(const std::string& label, bool& value, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		bool changed = UI::Checkbox(("##" + label).c_str(), &value);
		EndPropertyRow();
		return changed;
	}
	
	bool PropertyDropdown(const std::string& label, int& selectedIndex, const std::vector<std::string>& options, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		bool changed = Dropdown(label, selectedIndex, options);
		EndPropertyRow();
		return changed;
	}
	
	bool PropertyDropdown(const std::string& label, int& selectedIndex, const char* const* options, int optionCount, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		bool changed = Dropdown(label, selectedIndex, options, optionCount);
		EndPropertyRow();
		return changed;
	}
	
	bool PropertyVec2(const std::string& label, glm::vec2& value, float speed, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		ScopedColor colors({
			{ImGuiCol_FrameBgActive, Colors::BgHover()}
		});
		ImGui::SetNextItemWidth(-1);
		bool changed = ImGui::DragFloat2(("##" + label).c_str(), glm::value_ptr(value), speed);
		EndPropertyRow();
		return changed;
	}
	
	bool PropertyVec3(const std::string& label, glm::vec3& value, float speed, const char* tooltip) {
		BeginPropertyRow(label, tooltip);
		ScopedColor colors({
			{ImGuiCol_FrameBgActive, Colors::BgHover()}
		});
		ImGui::SetNextItemWidth(-1);
		bool changed = ImGui::DragFloat3(("##" + label).c_str(), glm::value_ptr(value), speed);
		EndPropertyRow();
		return changed;
	}

} // namespace Lunex::UI
