#include "stpch.h"
#include "SculptToolbar.h"

#include "Editor/Sculpt/SculptSession.h"
#include "UI/Icons/ImageIcon.h"
#include "UI/UICore.h"
#include "UI/UIComponents.h"

#include <imgui.h>

#include <algorithm>
#include <string>
#include <vector>

namespace Lunex {

	namespace {
		constexpr float kButtonSize = 36.0f;
		constexpr float kSpacing = 3.0f;
		constexpr float kGroupGap = 9.0f;  // with a line in it
		constexpr float kPadding = 6.0f;
		constexpr float kTop = 122.0f;     // below the mode selector, the brush settings and the name of the view
		constexpr float kBottom = 90.0f;   // above the texture of the brush

		// The brushes of a group go together; the erosion and the mask share theirs
		int SectionOf(Terrain::BrushGroup group) { return group == Terrain::BrushGroup::Mask ? static_cast<int>(Terrain::BrushGroup::Erosion) : static_cast<int>(group); }

		float HeightWith(const std::vector<int>& sections, int columns) {
			float height = kPadding * 2.0f + kGroupGap * static_cast<float>(sections.size() - 1);
			for (int n : sections) {
				const int rows = (n + columns - 1) / columns;
				height += rows * (kButtonSize + kSpacing) - kSpacing;
			}
			return height;
		}

		// File of each brush picture (Resources/Icons/Sculpt), in BrushType order
		const char* kIconFiles[] = { "BrushDraw", "BrushSmooth", "BrushFlatten", "BrushLevel", "BrushSharpen", "BrushNoise",
			"BrushTerrace", "BrushGrab", "BrushThermalErosion", "BrushHydraulicErosion", "BrushClay", "BrushLayer", "BrushCrease", "BrushPinch",
			"BrushPolish", "BrushSmudge", "BrushRamp", "BrushStamp", "BrushRestore", "BrushMask" };
		static_assert(sizeof(kIconFiles) / sizeof(kIconFiles[0]) == static_cast<size_t>(Terrain::BrushType::Count));
	}

	void SculptToolbar::LoadIcons() {
		for (size_t i = 0; i < m_Icons.size(); i++) m_Icons[i] = UI::LoadImageIcon(std::string("Sculpt/") + kIconFiles[i] + ".png");
	}

	void SculptToolbar::OnImGuiRender(SculptSession& session, const glm::vec2& viewportMin, const glm::vec2& viewportSize, bool enabled) {
		using namespace UI;
		const auto& brushes = Terrain::Brushes::All();
		std::vector<int> sections;
		for (size_t i = 0; i < brushes.size(); i++) {
			if (i == 0 || SectionOf(brushes[i].Group) != SectionOf(brushes[i - 1].Group)) sections.push_back(0);
			sections.back()++;
		}
		// Three in a row; more when the viewport is not tall enough
		const float room = viewportSize.y - kTop - kBottom;
		if (viewportSize.x < 200.0f || room < kButtonSize * 2.0f) return;
		int columns = 3;
		while (columns < static_cast<int>(brushes.size()) && HeightWith(sections, columns) > room) columns++;
		const float height = HeightWith(sections, columns);

		ImGui::SetNextWindowPos(ImVec2(viewportMin.x + 10.0f, viewportMin.y + kTop), ImGuiCond_Always);
		ImGui::SetNextWindowSize(ImVec2((kButtonSize + kSpacing) * columns - kSpacing + kPadding * 2.0f, height), ImGuiCond_Always);
		ScopedStyle padding(ImGuiStyleVar_WindowPadding, ImVec2(kPadding, kPadding));
		ScopedStyle rounding(ImGuiStyleVar_WindowRounding, 6.0f);
		ScopedStyle spacing(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, kSpacing));
		ScopedStyle border(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ScopedColor colors({ { ImGuiCol_WindowBg, Color(0.09f, 0.09f, 0.10f, 0.86f) }, { ImGuiCol_Border, Color(0, 0, 0, 0) } });
		const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
			ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking;

		ImGui::Begin("##SculptToolbar", nullptr, flags);
		const ImVec2 origin = ImGui::GetCursorPos();
		const ImVec2 corner = ImGui::GetCursorScreenPos();
		float y = 0.0f;
		int column = 0;
		for (size_t i = 0; i < brushes.size(); i++) {
			const Terrain::BrushInfo& info = brushes[i];
			if (i > 0 && SectionOf(info.Group) != SectionOf(brushes[i - 1].Group)) {
				y += kButtonSize + kGroupGap;
				column = 0;
				const float at = corner.y + y - kGroupGap * 0.5f;
				ImGui::GetWindowDrawList()->AddLine(ImVec2(corner.x, at), ImVec2(corner.x + (kButtonSize + kSpacing) * columns - kSpacing, at), IM_COL32(255, 255, 255, 28));
			}
			else if (column == columns) { y += kButtonSize + kSpacing; column = 0; }
			ImGui::SetCursorPos(ImVec2(origin.x + (kButtonSize + kSpacing) * static_cast<float>(column++), origin.y + y));
			const std::string about = std::string(info.Description) + (info.Invertible ? "\nShift: the opposite" : "") + "\n" + Terrain::Brushes::GroupName(info.Group);
			ToolbarButtonProps props;
			props.Id = info.Name;
			props.Icon = m_Icons[static_cast<size_t>(info.Type)];
			props.FallbackText = info.Name;
			props.Size = kButtonSize;
			props.IconPadding = 0.09f;
			props.OutlineSelected = true;
			props.IsSelected = info.Type == session.GetBrushType();
			props.IsEnabled = enabled;
			props.TooltipTitle = info.Name;
			props.TooltipDescription = about.c_str();
			props.Tint = enabled ? Color(1.0f, 1.0f, 1.0f, 1.0f) : Colors::TextMuted();
			if (ToolbarButton(props)) session.SelectBrush(info.Type);
		}
		ImGui::End();
	}

}
