#include "stpch.h"
#include "SequenceScreen.h"

#include "ImGui/ImGuiLayer.h"
#include "Interface/UIItems.h"
#include "Interface/UIText.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex::Cinematics {

	namespace {
		constexpr float kWide = 2.39f;   // shape of the picture with the bars

		void Letters(ImDrawList* dl, ImFont* font, float size, const ImVec2& at, const glm::vec3& color, float alpha, const char* begin, const char* end) {
			const ImU32 edge = ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, 0.75f * alpha * alpha));
			const float o = std::max(size * 0.05f, 1.0f);
			for (int x = -1; x <= 1; x++)
				for (int y = -1; y <= 1; y++)
					if (x || y) dl->AddText(font, size, ImVec2(at.x + o * static_cast<float>(x), at.y + o * static_cast<float>(y)), edge, begin, end);
			dl->AddText(font, size, at, ImGui::ColorConvertFloat4ToU32(ImVec4(color.r, color.g, color.b, alpha)), begin, end);
		}
	}

	ScreenState& Screen() { static ScreenState state; return state; }

	void DrawScreen(ImDrawList* dl, const glm::vec2& min, const glm::vec2& size) {
		const ScreenState& s = Screen();
		if (!dl || size.x < 1.0f || size.y < 1.0f) return;
		const glm::vec2 max = min + size;
		float bar = 0.0f;
		if (s.Bars > 0.0f) {
			bar = std::max((size.y - size.x / kWide) * 0.5f, 0.0f) * s.Bars;
			dl->AddRectFilled(ImVec2(min.x, min.y), ImVec2(max.x, min.y + bar), IM_COL32_BLACK);
			dl->AddRectFilled(ImVec2(min.x, max.y - bar), ImVec2(max.x, max.y), IM_COL32_BLACK);
		}
		if (s.Fade > 0.0f)
			dl->AddRectFilled(ImVec2(min.x, min.y), ImVec2(max.x, max.y), ImGui::ColorConvertFloat4ToU32(ImVec4(s.FadeColor.r, s.FadeColor.g, s.FadeColor.b, s.Fade)));

		if (s.SubtitleAlpha <= 0.0f || s.Subtitle.empty()) return;
		const InterfaceFonts& fonts = ImGuiLayer::Fonts();
		ImFont* font = fonts.Medium ? fonts.Medium : fonts.Regular ? fonts.Regular : ImGui::GetFont();
		const float height = std::max(size.y * 0.038f, 12.0f), step = height * 1.25f;
		const std::string text = Localization::Show(s.Subtitle), speaker = s.Speaker.empty() ? std::string() : Localization::Show(s.Speaker);
		const auto lines = GameUI::BreakLines(font, height, text, size.x * 0.7f);
		float y = max.y - std::max(bar, size.y * 0.05f) - size.y * 0.025f - step * static_cast<float>(lines.size());
		if (!speaker.empty()) {
			const float small = height * 0.8f;
			const float width = font->CalcTextSizeA(small, FLT_MAX, 0.0f, speaker.c_str()).x;
			Letters(dl, font, small, ImVec2(min.x + (size.x - width) * 0.5f, y - small * 1.25f), { 1.0f, 0.82f, 0.42f }, s.SubtitleAlpha, speaker.data(), speaker.data() + speaker.size());
		}
		for (const auto& line : lines) {
			if (line.Begin != line.End) Letters(dl, font, height, ImVec2(min.x + (size.x - line.Width) * 0.5f, y), glm::vec3(1.0f), s.SubtitleAlpha, line.Begin, line.End);
			y += step;
		}
	}

}
