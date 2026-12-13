#include "stpch.h"
#include "SculptToolbar.h"

#include "Editor/Sculpt/SculptSession.h"
#include "UI/Icons/ImageIcon.h"
#include "UI/UICore.h"
#include "UI/UIComponents.h"

#include <imgui.h>

#include <string>

namespace Lunex {

	namespace {
		constexpr float kButtonSize = 32.0f;
		constexpr float kSpacing = 6.0f;
		constexpr float kPadding = 12.0f;
		constexpr float kTop = 96.0f;   // below the mode selector and the brush settings

		// File of each brush picture (Resources/Icons/Sculpt), in BrushType order
		const char* kIconFiles[] = { "BrushDraw", "BrushSmooth", "BrushFlatten", "BrushLevel", "BrushSharpen", "BrushNoise",
			"BrushTerrace", "BrushGrab", "BrushThermalErosion", "BrushHydraulicErosion" };
		static_assert(sizeof(kIconFiles) / sizeof(kIconFiles[0]) == static_cast<size_t>(Terrain::BrushType::Count));
	}

	void SculptToolbar::LoadIcons() {
		for (size_t i = 0; i < m_Icons.size(); i++) m_Icons[i] = UI::LoadImageIcon(std::string("Sculpt/") + kIconFiles[i] + ".png");
	}

	void SculptToolbar::OnImGuiRender(SculptSession& session, const glm::vec2& viewportMin, const glm::vec2& viewportSize, bool enabled) {
		using namespace UI;
		const auto& brushes = Terrain::Brushes::All();
		const float count = static_cast<float>(brushes.size());
		const float height = kButtonSize * count + kSpacing * (count - 1.0f) + kPadding * 2.0f;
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

		ImGui::Begin("##SculptToolbar", nullptr, flags);
		for (const Terrain::BrushInfo& info : brushes) {
			ToolbarButtonProps props;
			props.Id = info.Name;
			props.Icon = m_Icons[static_cast<size_t>(info.Type)];
			props.FallbackText = info.Name;
			props.Size = kButtonSize;
			props.IsSelected = info.Type == session.GetBrushType();
			props.IsEnabled = enabled;
			props.TooltipTitle = info.Name;
			props.TooltipDescription = info.Description;
			props.Tint = enabled ? Colors::TextPrimary() : Colors::TextMuted();
			if (ToolbarButton(props)) session.SelectBrush(info.Type);
		}
		ImGui::End();
	}

}
