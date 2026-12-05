#include "stpch.h"
#include "ViewportOverlayBar.h"

#include "../UI/Icons/Icons.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr float kButton = 26.0f;
		constexpr float kGap = 2.0f;
		constexpr float kGroupGap = 10.0f;
		constexpr float kPadding = 4.0f;
		constexpr float kRightMargin = 150.0f;   // the navigation gizmo lives there
	}

	void ViewportOverlayBar::Draw(ViewportSettings& settings, const ViewportRect& viewport, bool enabled) {
		using namespace UI;
		m_Over = false;
		if (viewport.Size().x < 420.0f || viewport.Size().y < 120.0f) return;

		// Snap toggle + steps | three shading modes
		const float width = kButton * 5 + kGap * 3 + kGroupGap + kPadding * 2;
		const ImVec2 origin(viewport.Max.x - kRightMargin - width, viewport.Min.y + 10.0f);
		const ImVec2 end(origin.x + width, origin.y + kButton + kPadding * 2);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(origin, end, IM_COL32(30, 30, 30, 200), 6.0f);
		dl->AddRect(origin, end, IM_COL32(70, 70, 70, 160), 6.0f);
		m_Over = ImGui::IsMouseHoveringRect(origin, end);

		ImGui::PushID("##ViewportOverlayBar");
		ImGui::SetCursorScreenPos(ImVec2(origin.x + kPadding, origin.y + kPadding));

		IconButtonProps props;
		props.Size = kButton;
		props.Enabled = enabled;

		props.Selected = settings.Snap.Enabled;
		props.Tooltip = "Snap while transforming (Ctrl inverts it)";
		if (IconButton("snap", Icon::Magnet, props)) settings.Snap.Enabled = !settings.Snap.Enabled;
		ImGui::SameLine(0.0f, kGap);
		props.Selected = false;
		props.Tooltip = "Snap steps";
		if (IconButton("snapsteps", Icon::Settings, props)) ImGui::OpenPopup("SnapSteps");

		ImGui::SameLine(0.0f, kGroupGap);
		struct Mode { ViewportShading Value; Icon Glyph; const char* Tip; };
		const Mode modes[] = {
			{ ViewportShading::Wireframe, Icon::Wireframe, "Wireframe: only the wires, see-through" },
			{ ViewportShading::RenderedWireframe, Icon::Solid, "Rendered with wireframe on top" },
			{ ViewportShading::Rendered, Icon::Rendered, "Rendered" },
		};
		for (int i = 0; i < 3; i++) {
			if (i) ImGui::SameLine(0.0f, kGap);
			props.Selected = settings.Shading == modes[i].Value;
			props.Tooltip = modes[i].Tip;
			ImGui::PushID(i);
			if (IconButton("shading", modes[i].Glyph, props)) settings.Shading = modes[i].Value;
			ImGui::PopID();
		}

		if (ImGui::BeginPopup("SnapSteps")) {
			m_Over = true;
			ImGui::TextDisabled("Snap steps");
			ImGui::SetNextItemWidth(120.0f);
			ImGui::DragFloat("Move", &settings.Snap.Translate, 0.01f, 0.001f, 100.0f, "%.3f m");
			ImGui::SetNextItemWidth(120.0f);
			ImGui::DragFloat("Rotate", &settings.Snap.Rotate, 0.5f, 0.1f, 180.0f, "%.1f deg");
			ImGui::SetNextItemWidth(120.0f);
			ImGui::DragFloat("Scale", &settings.Snap.Scale, 0.01f, 0.001f, 10.0f, "%.3f");
			ImGui::EndPopup();
		}
		ImGui::PopID();
	}

}
