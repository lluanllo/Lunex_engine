#include "stpch.h"
#include "WeightPaintToolbar.h"

#include "Editor/WeightPaint/WeightPaintSession.h"
#include "UI/UICore.h"
#include "UI/UIComponents.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr float kButtonSize = 32.0f;
		constexpr float kSpacing = 6.0f;
		constexpr float kPadding = 12.0f;

		struct ToolInfo { WeightTool Tool; const char* Name; const char* Description; };
		const ToolInfo kTools[] = {
			{ WeightTool::Draw, "Draw", "Paints the weight on the active group (Ctrl: subtract). Within one stroke a vertex goes no further than one dab" },
			{ WeightTool::Blur, "Blur", "Each vertex towards the average of its neighbours: soft transitions" },
			{ WeightTool::Average, "Average", "Every vertex under the brush towards the average weight there" },
			{ WeightTool::Smear, "Smear", "Drags the weights along the mouse" },
			{ WeightTool::Gradient, "Gradient", "Drag a line: the weight at the start fades to 0 at the end (Radial in the header)" },
			{ WeightTool::Sample, "Sample", "Click: the brush takes the weight under the mouse. Shift+click: the strongest group there becomes the active one" },
		};

		// The tool pictures, drawn so they stay sharp at any size
		void DrawToolIcon(ImDrawList* dl, WeightTool tool, ImVec2 c, float s, ImU32 col) {
			const ImU32 soft = (col & 0x00FFFFFF) | 0x66000000;
			switch (tool) {
				case WeightTool::Draw: {   // a brush: handle and tip
					dl->AddLine(ImVec2(c.x + s * 0.32f, c.y - s * 0.32f), ImVec2(c.x - s * 0.02f, c.y + s * 0.02f), col, s * 0.12f);
					dl->AddCircleFilled(ImVec2(c.x - s * 0.14f, c.y + s * 0.14f), s * 0.13f, col, 12);
					dl->AddTriangleFilled(ImVec2(c.x - s * 0.24f, c.y + s * 0.2f), ImVec2(c.x - s * 0.06f, c.y + s * 0.26f), ImVec2(c.x - s * 0.36f, c.y + s * 0.38f), col);
					break;
				}
				case WeightTool::Blur: {   // a drop that fades out
					for (int k = 3; k >= 1; k--) dl->AddCircleFilled(c, s * 0.12f * k, (col & 0x00FFFFFF) | (static_cast<ImU32>(90 - k * 20) << 24), 20);
					dl->AddCircleFilled(c, s * 0.1f, col, 12);
					break;
				}
				case WeightTool::Average: {   // three bars evened out
					for (int k = -1; k <= 1; k++) {
						const float x = c.x + k * s * 0.2f;
						dl->AddRectFilled(ImVec2(x - s * 0.07f, c.y - s * 0.05f), ImVec2(x + s * 0.07f, c.y + s * 0.32f), col, 1.5f);
					}
					dl->AddLine(ImVec2(c.x - s * 0.35f, c.y - s * 0.16f), ImVec2(c.x + s * 0.35f, c.y - s * 0.16f), soft, 1.5f);
					break;
				}
				case WeightTool::Smear: {   // a finger stroke
					dl->PathArcTo(ImVec2(c.x, c.y + s * 0.35f), s * 0.42f, -2.6f, -0.55f, 14);
					dl->PathStroke(col, 0, s * 0.14f);
					dl->AddCircleFilled(ImVec2(c.x + s * 0.31f, c.y + s * 0.07f), s * 0.11f, col, 10);
					break;
				}
				case WeightTool::Gradient: {   // a red to blue bar
					const ImVec2 a(c.x - s * 0.36f, c.y - s * 0.16f), b(c.x + s * 0.36f, c.y + s * 0.16f);
					dl->AddRectFilledMultiColor(a, b, IM_COL32(235, 60, 40, 255), IM_COL32(40, 70, 230, 255), IM_COL32(40, 70, 230, 255), IM_COL32(235, 60, 40, 255));
					dl->AddRect(a, b, col, 2.0f, 0, 1.2f);
					break;
				}
				case WeightTool::Sample: {   // an eyedropper
					dl->AddLine(ImVec2(c.x - s * 0.3f, c.y + s * 0.3f), ImVec2(c.x + s * 0.1f, c.y - s * 0.1f), col, s * 0.1f);
					dl->AddCircleFilled(ImVec2(c.x + s * 0.2f, c.y - s * 0.2f), s * 0.14f, col, 12);
					dl->AddCircleFilled(ImVec2(c.x - s * 0.33f, c.y + s * 0.33f), s * 0.05f, col, 8);
					break;
				}
				default: break;
			}
		}
	}

	void WeightPaintToolbar::OnImGuiRender(WeightPaintSession& session, const glm::vec2& viewportMin, const glm::vec2& viewportSize, float top, bool enabled) {
		using namespace UI;
		const float count = static_cast<float>(sizeof(kTools) / sizeof(kTools[0]));
		const float height = kButtonSize * count + kSpacing * (count - 1.0f) + kPadding * 2.0f;
		// Below the mode selector and the tool settings (they wrap on narrow viewports)
		const float kTop = std::max(96.0f, top - viewportMin.y + 10.0f);
		if (viewportSize.x < 100.0f || viewportSize.y < kTop + height * 0.5f) return;

		ImGui::SetNextWindowPos(ImVec2(viewportMin.x + 10.0f, viewportMin.y + kTop), ImGuiCond_Always);
		ImGui::SetNextWindowSize(ImVec2(kButtonSize + kPadding * 2.0f, height), ImGuiCond_Always);
		ScopedStyle padding(ImGuiStyleVar_WindowPadding, ImVec2(kPadding, kPadding));
		ScopedStyle rounding(ImGuiStyleVar_WindowRounding, 8.0f);
		ScopedStyle spacing(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, kSpacing));
		ScopedStyle border(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ScopedColor colors({ { ImGuiCol_WindowBg, Color(0, 0, 0, 0) }, { ImGuiCol_Border, Color(0, 0, 0, 0) } });
		const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
			ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking;

		ImGui::Begin("##WeightPaintToolbar", nullptr, flags);
		for (const ToolInfo& info : kTools) {
			ToolbarButtonProps props;
			props.Id = info.Name;
			props.Size = kButtonSize;
			props.IsSelected = info.Tool == session.GetTool();
			props.IsEnabled = enabled;
			props.TooltipTitle = info.Name;
			props.TooltipDescription = info.Description;
			if (ToolbarButton(props)) session.SetTool(info.Tool);
			const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
			const ImU32 tint = ImGui::GetColorU32((enabled ? Colors::TextPrimary() : Colors::TextMuted()).ToImVec4());
			DrawToolIcon(ImGui::GetWindowDrawList(), info.Tool, ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), kButtonSize * 0.8f, tint);
		}
		ImGui::End();
	}

}
