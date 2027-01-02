#include "stpch.h"
#include "HairCombToolbar.h"

#include "Editor/HairComb/HairCombSession.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/UICore.h"
#include "UI/UIComponents.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		using Nature::Comb;

		constexpr float kButtonSize = 32.0f;
		constexpr float kSpacing = 6.0f;
		constexpr float kPadding = 12.0f;

		struct ToolInfo { Comb Tool; const char* Name; const char* Description; };
		const ToolInfo kTools[] = {
			{ Comb::Comb, "Comb", "Drag to push the hair the way the mouse goes (C)" },
			{ Comb::Lengthen, "Lengthen", "Longer while held (Ctrl: shorter)" },
			{ Comb::Shorten, "Shorten", "Shorter while held (Ctrl: longer)" },
			{ Comb::Smooth, "Smooth", "Each guide towards those around it (Shift with any tool)" },
			{ Comb::Puff, "Puff", "Stands the hair up (Ctrl: flatten)" },
			{ Comb::Flatten, "Flatten", "Lays the hair on the skin (Ctrl: puff)" },
			{ Comb::Gel, "Gel", "Holds it: it does not move where it is painted (Ctrl: wash)" },
			{ Comb::Wash, "Wash", "Takes the gel out (Ctrl: gel)" },
		};

		// The tool pictures, drawn so they stay sharp at any size
		void DrawToolIcon(ImDrawList* dl, Comb tool, ImVec2 c, float s, ImU32 col) {
			const auto at = [&](float x, float y) { return ImVec2(c.x + s * x, c.y + s * y); };
			const auto line = [&](float x0, float y0, float x1, float y1) { dl->AddLine(at(x0, y0), at(x1, y1), col, s * 0.08f); };
			switch (tool) {
				case Comb::Comb:   // a comb: its back and its teeth
					line(-0.36f, -0.18f, 0.36f, -0.18f);
					for (int k = -3; k <= 3; k++) line(k * 0.11f, -0.18f, k * 0.11f, 0.24f);
					break;
				case Comb::Lengthen:   // an arrow up from the skin
				case Comb::Shorten: {  // and one down to it
					const float tip = tool == Comb::Lengthen ? -0.34f : 0.2f, back = tool == Comb::Lengthen ? -0.14f : 0.0f;
					line(0.0f, -0.34f, 0.0f, 0.2f);
					line(0.0f, tip, -0.18f, back);
					line(0.0f, tip, 0.18f, back);
					line(-0.3f, 0.34f, 0.3f, 0.34f);
					break;
				}
				case Comb::Smooth:   // two calm waves
					for (int k = 0; k < 2; k++) {
						const float y = -0.14f + 0.28f * k;
						dl->AddBezierCubic(at(-0.36f, y), at(-0.12f, y - 0.2f), at(0.12f, y + 0.2f), at(0.36f, y), col, s * 0.08f);
					}
					break;
				case Comb::Puff:   // hairs standing
					for (int k = -2; k <= 2; k++) line(k * 0.08f, 0.3f, k * 0.19f, -0.3f);
					break;
				case Comb::Flatten:   // hairs lying
					for (int k = -1; k <= 1; k++) line(-0.32f + 0.12f * k, 0.3f, 0.28f + 0.12f * k, 0.08f);
					line(-0.44f, 0.34f, 0.44f, 0.34f);
					break;
				case Comb::Gel:   // a drop, and one crossed out
				case Comb::Wash:
					dl->PathLineTo(at(0.0f, -0.4f));
					dl->PathBezierQuadraticCurveTo(at(0.34f, 0.04f), at(0.22f, 0.24f));
					dl->PathBezierQuadraticCurveTo(at(0.0f, 0.5f), at(-0.22f, 0.24f));
					dl->PathBezierQuadraticCurveTo(at(-0.34f, 0.04f), at(0.0f, -0.4f));
					if (tool == Comb::Gel) { dl->PathFillConcave(col); break; }
					dl->PathStroke(col, 0, s * 0.08f);
					line(-0.38f, 0.38f, 0.38f, -0.34f);
					break;
				default: break;
			}
		}
	}

	const char* HairCombToolbar::ToolName(HairCombSession& session) {
		const Comb tool = session.Brush().Tool;
		for (const ToolInfo& info : kTools)
			if (info.Tool == tool) return info.Name;
		return "";
	}

	void HairCombToolbar::OnImGuiRender(HairCombSession& session, const glm::vec2& viewportMin, const glm::vec2& viewportSize, float top, bool enabled) {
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

		ImGui::Begin("##HairCombToolbar", nullptr, flags);
		for (const ToolInfo& info : kTools) {
			ToolbarButtonProps props;
			props.Id = info.Name;
			props.Size = kButtonSize;
			props.IsSelected = info.Tool == session.Brush().Tool;
			props.IsEnabled = enabled;
			props.TooltipTitle = info.Name;
			props.TooltipDescription = info.Description;
			if (ToolbarButton(props)) session.Brush().Tool = info.Tool;
			const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
			const ImU32 tint = ImGui::GetColorU32((enabled ? Colors::TextPrimary() : Colors::TextMuted()).ToImVec4());
			DrawToolIcon(ImGui::GetWindowDrawList(), info.Tool, ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), kButtonSize * 0.8f, tint);
		}
		ImGui::End();
	}

	bool HairCombToolbar::DrawSettings(HairCombSession& session, float wrapX) {
		HairCombBrush& brush = session.Brush();
		const auto tip = [](const char* text) { if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text); };
		// On the same line while it fits left of the navigation gizmo, else on the next one
		const auto place = [wrapX](float width) {
			ImGui::SameLine(0.0f, 8.0f);
			if (ImGui::GetCursorScreenPos().x + width > wrapX) ImGui::NewLine();
		};

		ImGui::SetNextItemWidth(110.0f);
		ImGui::DragFloat("##CombRadius", &brush.Radius, 0.5f, 10.0f, 300.0f, "Radius %.0f px", ImGuiSliderFlags_AlwaysClamp);
		tip("Radius in pixels ([ and ], or F and the mouse)");
		place(120.0f);
		ImGui::SetNextItemWidth(120.0f);
		UI::SliderFloat("##CombStrength", &brush.Strength, 0.05f, 1.0f, "Strength %.2f");
		tip("Strength (Shift+[ and ])");
		place(90.0f);
		UI::Checkbox("Front Only", &brush.FrontOnly);
		tip("Only the hair of the skin that faces the camera");
		place(70.0f);
		UI::Checkbox("Guides", &brush.Guides);
		tip("Shows the guides the brush moves");
		place(80.0f);
		UI::Checkbox("Mirror X", &brush.MirrorX);
		tip("Combs the other side of the mesh too");
		place(55.0f);
		if (ImGui::Button("Reset")) session.Reset();
		tip("Forgets the combing: the hair grows as its settings say");
		place(50.0f);
		const bool done = ImGui::Button("Done");
		tip("Back to Object Mode");
		return done;
	}

}
