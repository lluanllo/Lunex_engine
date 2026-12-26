#include "stpch.h"
#include "ViewportOverlayBar.h"
#include "UI/Controls/ContextMenu.h"

#include "../UI/Icons/Icons.h"
#include "RHI/RHI.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr float kButton = 26.0f;
		constexpr float kGap = 2.0f;
		constexpr float kGroupGap = 10.0f;
		constexpr float kPadding = 4.0f;
		constexpr float kRightMargin = 116.0f;   // the navigation gizmo lives there
	}

	namespace {
		// The triangle groups are of the Vulkan renderer only
		int ShadingModes() { return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan ? 4 : 3; }

		// Snap toggle + steps | camera to view, lock camera | overlays, gizmos, interface, sound | shading modes
		float Width() {
			const int shading = ShadingModes();
			return kButton * (8 + shading) + kGap * (4 + shading) + kGroupGap * 3 + kPadding * 2;
		}
		constexpr float kNeeds = 616.0f;   // narrower viewports go without it
	}

	float ViewportOverlayBar::ReservedWidth(float viewportWidth) { return viewportWidth < kNeeds ? 0.0f : Width() + kRightMargin; }

	ViewportBarAction ViewportOverlayBar::Draw(ViewportSettings& settings, const ViewportRect& viewport, bool enabled) {
		using namespace UI;
		m_Over = false;
		ViewportBarAction action = ViewportBarAction::None;
		if (viewport.Size().x < kNeeds || viewport.Size().y < 120.0f) return action;

		const float width = Width();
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
		props.Tooltip = "Camera to View: move the selected camera (else the primary one) to this view (Ctrl+Alt+Numpad 0)";
		if (IconButton("cameratoview", Icon::EntityCamera, props)) action = ViewportBarAction::CameraToView;
		ImGui::SameLine(0.0f, kGap);
		props.Selected = settings.LockCameraToView;
		props.Tooltip = "Lock Camera to View: look through the camera and move it by navigating the view";
		if (IconButton("lockcamera", Icon::Lock, props)) settings.LockCameraToView = !settings.LockCameraToView;

		ImGui::SameLine(0.0f, kGroupGap);
		props.Selected = settings.ShowOverlays;
		props.Tooltip = "Overlays: grid, outlines, icons, camera frustums, colliders (Shift+Alt+Z)";
		if (IconButton("overlays", Icon::Eye, props)) settings.ShowOverlays = !settings.ShowOverlays;
		ImGui::SameLine(0.0f, kGap);
		props.Selected = settings.ShowGizmos;
		props.Tooltip = "Gizmos: transform and navigation gizmos";
		if (IconButton("gizmos", Icon::Move, props)) settings.ShowGizmos = !settings.ShowGizmos;
		ImGui::SameLine(0.0f, kGap);
		props.Selected = settings.ShowInterface;
		props.Tooltip = "Game interface: show every canvas over the scene (off: only the canvas of the selected element)";
		if (IconButton("interface", Icon::Frame, props)) settings.ShowInterface = !settings.ShowInterface;
		ImGui::SameLine(0.0f, kGap);
		props.Selected = settings.HearScene;
		props.Tooltip = "Hear the scene without playing it: what plays on start, the music and the zones, from this view";
		if (IconButton("hear", Icon::AssetAudio, props)) settings.HearScene = !settings.HearScene;

		ImGui::SameLine(0.0f, kGroupGap);
		struct Mode { ViewportShading Value; Icon Glyph; const char* Tip; };
		const Mode modes[] = {
			{ ViewportShading::Wireframe, Icon::Wireframe, "Wireframe: only the wires, see-through" },
			{ ViewportShading::RenderedWireframe, Icon::Solid, "Rendered with wireframe on top" },
			{ ViewportShading::Rendered, Icon::Rendered, "Rendered" },
			{ ViewportShading::TriangleGroups, Icon::TriangleGroups, "Triangle groups: what is drawn of each mesh. A color for each group of the large ones,\nand for the others one for their level of detail (white: whole; green, yellow, orange, red: coarser)" },
		};
		for (int i = 0; i < ShadingModes(); i++) {
			if (i) ImGui::SameLine(0.0f, kGap);
			props.Selected = settings.Shading == modes[i].Value;
			props.Tooltip = modes[i].Tip;
			ImGui::PushID(i);
			if (IconButton("shading", modes[i].Glyph, props)) settings.Shading = modes[i].Value;
			ImGui::PopID();
		}

		if (ContextMenu::Begin("SnapSteps")) {
			m_Over = true;
			ContextMenu::Section("Snap steps");
			ImGui::SetNextItemWidth(120.0f);
			ImGui::DragFloat("Move", &settings.Snap.Translate, 0.01f, 0.001f, 100.0f, "%.3f m");
			ImGui::SetNextItemWidth(120.0f);
			ImGui::DragFloat("Rotate", &settings.Snap.Rotate, 0.5f, 0.1f, 180.0f, "%.1f deg");
			ImGui::SetNextItemWidth(120.0f);
			ImGui::DragFloat("Scale", &settings.Snap.Scale, 0.01f, 0.001f, 10.0f, "%.3f");
			ContextMenu::End();
		}
		ImGui::PopID();
		return action;
	}

}
