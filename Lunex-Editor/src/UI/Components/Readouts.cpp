#include "stpch.h"
#include "Readouts.h"

#include "ImGui/ImGuiLayer.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace Lunex::UI {

	namespace {
		ImU32 Ink(const Color& color, float alpha = 1.0f) {
			ImVec4 c = color.ToImVec4();
			c.w *= alpha;
			return ImGui::GetColorU32(c);
		}

		float RightEdge() { return ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x; }
	}

	void Tiles(std::initializer_list<Tile> tiles) {
		const float gap = 6.0f, line = ImGui::GetTextLineHeight(), big = ImGui::GetFontSize() * 1.25f;
		const float width = ImGui::GetContentRegionAvail().x, height = line + big + 17.0f;
		// Even rows: 5 tiles are 3 and 2, never 4 and 1
		const int count = static_cast<int>(tiles.size()), fit = std::clamp(static_cast<int>((width + gap) / (ImGui::GetFontSize() * 6.6f + gap)), 1, count);
		const int rows = (count + fit - 1) / fit, columns = (count + rows - 1) / rows;
		const float each = (width - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
		const ImVec2 start = ImGui::GetCursorScreenPos();
		ImDrawList* const dl = ImGui::GetWindowDrawList();
		int i = 0;
		for (const Tile& t : tiles) {
			const ImVec2 at(start.x + static_cast<float>(i % columns) * (each + gap), start.y + static_cast<float>(i / columns) * (height + gap));
			const ImVec2 end(at.x + each, at.y + height);
			const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, end);
			dl->AddRectFilled(at, end, Ink(hovered && t.Help ? Colors::BgHover() : Colors::BgLight()), 5.0f);
			dl->PushClipRect(at, ImVec2(end.x - 4.0f, end.y), true);
			dl->AddText(ImVec2(at.x + 9.0f, at.y + 6.0f), Ink(Colors::TextMuted()), t.Label);
			dl->AddText(ImGuiLayer::Fonts().SemiBold, big, ImVec2(at.x + 9.0f, at.y + line + 8.0f), Ink(t.Tint), t.Value.c_str());
			dl->PopClipRect();
			if (hovered && t.Help) ImGui::SetTooltip("%s", t.Help);
			i++;
		}
		ImGui::Dummy(ImVec2(width, static_cast<float>(rows) * (height + gap) - gap));
	}

	void Plot(const char* id, std::initializer_list<PlotLine> lines, size_t room, const char* format, float least, float height) {
		const float width = std::max(ImGui::GetContentRegionAvail().x, 1.0f);
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton(id, ImVec2(width, height));
		const bool hovered = ImGui::IsItemHovered();
		ImDrawList* const dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), Ink(Colors::BgDark()), 5.0f);
		dl->PushClipRect(p, ImVec2(p.x + width, p.y + height), true);

		float top = least;
		for (const PlotLine& l : lines) for (float v : l.Values) top = std::max(top, v * 1.15f);
		for (int i = 1; i < 4; i++) {
			const float y = p.y + height * static_cast<float>(i) / 4.0f;
			dl->AddLine(ImVec2(p.x, y), ImVec2(p.x + width, y), Ink(Colors::BorderLight(), 0.45f));
		}

		const float step = width / static_cast<float>(std::max<size_t>(room, 2) - 1), base = p.y + height;
		const auto point = [&](const PlotLine& l, size_t i) {
			return ImVec2(p.x + width - step * static_cast<float>(l.Values.size() - 1 - i), base - std::clamp(l.Values[i] / top, 0.0f, 1.0f) * (height - 2.0f));
		};
		for (const PlotLine& l : lines) {
			for (size_t i = 1; i < l.Values.size(); i++) {
				const ImVec2 a = point(l, i - 1), b = point(l, i);
				dl->AddQuadFilled(a, b, ImVec2(b.x, base), ImVec2(a.x, base), Ink(l.Tint, 0.10f));
				dl->AddLine(a, b, Ink(l.Tint), 1.6f);
			}
		}

		char text[64];
		std::snprintf(text, sizeof(text), format, top);
		dl->AddText(ImVec2(p.x + 6.0f, p.y + 4.0f), Ink(Colors::TextMuted()), text);
		// Names and what they are now, or what they were under the mouse
		const size_t back = hovered ? static_cast<size_t>((p.x + width - ImGui::GetIO().MousePos.x) / step + 0.5f) : 0;
		if (hovered) dl->AddLine(ImVec2(ImGui::GetIO().MousePos.x, p.y), ImVec2(ImGui::GetIO().MousePos.x, base), Ink(Colors::TextMuted()));
		float x = p.x + width - 8.0f;
		for (auto l = std::rbegin(lines); l != std::rend(lines); ++l) {
			char value[48] = "-";
			if (back < l->Values.size()) std::snprintf(value, sizeof(value), format, l->Values[l->Values.size() - 1 - back]);
			const std::string label = std::string(l->Name) + "  " + value;
			x -= ImGui::CalcTextSize(label.c_str()).x;
			dl->AddText(ImVec2(x, p.y + 4.0f), Ink(l->Tint), label.c_str());
			x -= 16.0f;
		}
		dl->PopClipRect();
	}

	bool BarRow(const char* id, const std::string& name, const std::string& detail, const std::string& value, float part, const Color& tint) {
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x, height = ImGui::GetTextLineHeight() + 8.0f;
		const bool clicked = ImGui::InvisibleButton(id, ImVec2(std::max(width, 1.0f), height));
		const bool hovered = ImGui::IsItemHovered();
		ImDrawList* const dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), Ink(hovered ? Colors::BgHover() : Colors::BgLight()), 4.0f);
		if (part > 0.0f) dl->AddRectFilled(p, ImVec2(p.x + std::max(width * std::min(part, 1.0f), 4.0f), p.y + height), Ink(tint, 0.24f), 4.0f);
		dl->PushClipRect(p, ImVec2(p.x + width, p.y + height), true);
		const float y = p.y + 4.0f, right = p.x + width - 8.0f - ImGui::CalcTextSize(value.c_str()).x;
		dl->AddText(ImVec2(right, y), Ink(Colors::TextPrimary()), value.c_str());
		const float middle = p.x + width * 0.52f;
		dl->PushClipRect(p, ImVec2(detail.empty() ? right - 6.0f : middle - 6.0f, p.y + height), true);
		dl->AddText(ImVec2(p.x + 8.0f, y), Ink(Colors::TextPrimary()), name.c_str());
		dl->PopClipRect();
		if (!detail.empty()) dl->AddText(ImVec2(middle, y), Ink(Colors::TextMuted()), detail.c_str());
		dl->PopClipRect();
		return clicked;
	}

	void Pill(const char* text, const Color& tint) {
		const ImVec2 size = ImGui::CalcTextSize(text);
		const ImVec2 box(size.x + 16.0f, size.y + 4.0f);
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float drop = std::max((ImGui::GetFrameHeight() - box.y) * 0.5f, 0.0f);
		const ImVec2 p(at.x, at.y + drop);
		ImGui::Dummy(ImVec2(box.x, std::max(box.y, ImGui::GetFrameHeight())));
		ImDrawList* const dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + box.x, p.y + box.y), Ink(tint, 0.16f), box.y * 0.5f);
		dl->AddText(ImVec2(p.x + 8.0f, p.y + 2.0f), Ink(tint), text);
	}

	void Chips(std::span<const std::string> names) {
		const float right = RightEdge();
		bool first = true;
		for (const std::string& name : names) {
			const ImVec2 size = ImGui::CalcTextSize(name.c_str());
			const ImVec2 box(size.x + 14.0f, size.y + 6.0f);
			if (!first) {
				ImGui::SameLine(0.0f, 5.0f);
				if (ImGui::GetCursorScreenPos().x + box.x > right) ImGui::NewLine();
			}
			first = false;
			const ImVec2 p = ImGui::GetCursorScreenPos();
			ImGui::Dummy(box);
			ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + box.x, p.y + box.y), Ink(Colors::BgHover()), 4.0f);
			ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 7.0f, p.y + 3.0f), Ink(Colors::TextSecondary()), name.c_str());
		}
	}

	void Note(Icon icon, const Color& tint, const std::string& text) {
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x, left = ImGui::GetTextLineHeight() + 22.0f;
		const ImVec2 size = ImGui::CalcTextSize(text.c_str(), nullptr, false, std::max(width - left - 10.0f, 40.0f));
		const float height = size.y + 14.0f;
		ImGui::Dummy(ImVec2(width, height));
		ImDrawList* const dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), Ink(tint, 0.10f), 4.0f);
		dl->AddRectFilled(p, ImVec2(p.x + 3.0f, p.y + height), Ink(tint), 4.0f, ImDrawFlags_RoundCornersLeft);
		DrawIcon(dl, icon, ImVec2(p.x + 11.0f, p.y + 7.0f), ImGui::GetTextLineHeight(), Ink(tint));
		dl->AddText(nullptr, 0.0f, ImVec2(p.x + left, p.y + 7.0f), Ink(Colors::TextPrimary()), text.c_str(), nullptr, std::max(width - left - 10.0f, 40.0f));
	}

}
