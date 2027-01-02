#include "stpch.h"
#include "ViewportModeSelector.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Controls/ContextMenu.h"

#include "Editor/HairComb/HairCombSession.h"
#include "Editor/Pose/PoseSession.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Editor/WeightPaint/WeightPaintSession.h"
#include "Viewport/ArmatureEditTool.h"
#include "Viewport/HairCombToolbar.h"
#include "Viewport/ScatterTool.h"
#include "Animation/Skin/VertexGroups.h"
#include "Scene/Components.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <string>

namespace Lunex {

	namespace {
		constexpr float kPadding = 4.0f;
		constexpr float kRounding = 7.0f;

		struct ModeInfo {
			const char* Name;
			const char* Shortcut;
			const char* Unavailable;   // why it can't be entered with the active entity
			ImU32 Accent;
		};
		const ModeInfo kModes[] = {
			{ "Object Mode", "", "", IM_COL32(240, 150, 60, 255) },
			{ "Sculpt Mode", "", "Select a terrain to sculpt it", IM_COL32(235, 110, 170, 255) },
			{ "Pose Mode", "Ctrl+Tab", "Select a rigged model with an Animator to pose it", IM_COL32(80, 160, 255, 255) },
			{ "Paint Vertex Groups", "", "Select a mesh to paint its vertex groups (or weights)", IM_COL32(120, 210, 90, 255) },
			{ "Edit Armature", "", "Select a model with an Armature (add one in the inspector)", IM_COL32(255, 170, 60, 255) },
			{ "Scatter Brush", "", "", IM_COL32(120, 230, 170, 255) },
			{ "Hair Comb", "", "Select hair that grows on a mesh to comb it", IM_COL32(215, 160, 100, 255) },
		};
		static_assert(sizeof(kModes) / sizeof(kModes[0]) == static_cast<size_t>(InteractionMode::Count));

		void Box(ImDrawList* draw, const ImVec2& min, const ImVec2& max) {
			draw->AddRectFilled(min, max, IM_COL32(28, 28, 30, 215), kRounding);
			draw->AddRect(min, max, IM_COL32(72, 72, 78, 170), kRounding);
		}

		void Tip(const char* text) {
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text);
		}

		// Little pictures of the modes, drawn so they stay sharp at any size
		void DrawModeIcon(ImDrawList* dl, InteractionMode mode, ImVec2 c, float s, ImU32 color, bool dim) {
			const ImU32 line = dim ? IM_COL32(120, 120, 120, 255) : color;
			const ImU32 fill = dim ? IM_COL32(70, 70, 70, 255) : (color & 0x00FFFFFF) | 0x55000000;
			switch (mode) {
				case InteractionMode::Object: {   // a cube seen from a corner
					const float r = s * 0.48f;
					ImVec2 top(c.x, c.y - r), ul(c.x - r * 0.87f, c.y - r * 0.5f), ur(c.x + r * 0.87f, c.y - r * 0.5f);
					ImVec2 dl_(c.x - r * 0.87f, c.y + r * 0.5f), dr(c.x + r * 0.87f, c.y + r * 0.5f), bottom(c.x, c.y + r);
					const ImVec2 hex[6] = { top, ur, dr, bottom, dl_, ul };
					dl->AddConvexPolyFilled(hex, 6, fill);
					const ImVec2 topFace[4] = { top, ur, c, ul };
					dl->AddConvexPolyFilled(topFace, 4, (line & 0x00FFFFFF) | 0x99000000);
					dl->AddPolyline(hex, 6, line, ImDrawFlags_Closed, 1.4f);
					dl->AddLine(c, ul, line, 1.2f); dl->AddLine(c, ur, line, 1.2f); dl->AddLine(c, bottom, line, 1.2f);
					break;
				}
				case InteractionMode::Sculpt: {   // a ball with a stroke pressed into it
					const float r = s * 0.42f;
					dl->AddCircleFilled(c, r, fill, 20);
					dl->AddCircle(c, r, line, 20, 1.4f);
					dl->PathArcTo(ImVec2(c.x - r * 0.15f, c.y - r * 0.95f), r * 1.1f, 0.55f * 3.14159265f, 0.95f * 3.14159265f, 10);
					dl->PathStroke(line, 0, 1.6f);
					dl->AddCircleFilled(ImVec2(c.x + r * 0.35f, c.y - r * 0.35f), r * 0.18f, line, 8);
					break;
				}
				case InteractionMode::Pose: {     // a bone, diagonal
					const float r = s * 0.5f;
					const ImVec2 a(c.x - r * 0.55f, c.y + r * 0.55f), b(c.x + r * 0.55f, c.y - r * 0.55f);
					dl->AddLine(a, b, line, s * 0.2f);
					const float k = s * 0.14f;
					for (int end = 0; end < 2; end++) {
						const ImVec2 p = end ? b : a;
						const float sx = end ? 1.0f : -1.0f;
						dl->AddCircleFilled(ImVec2(p.x + sx * k * 0.9f, p.y + sx * k * 0.35f), k, line, 10);
						dl->AddCircleFilled(ImVec2(p.x - sx * k * 0.35f, p.y - sx * k * 0.9f), k, line, 10);
					}
					break;
				}
				case InteractionMode::WeightPaint: {   // a drop with the weight colors, blue to red
					const float r = s * 0.36f;
					const ImVec2 b(c.x, c.y + s * 0.12f);
					const ImU32 ramp[4] = { IM_COL32(40, 70, 230, 255), IM_COL32(40, 200, 90, 255), IM_COL32(240, 220, 40, 255), IM_COL32(235, 60, 40, 255) };
					if (dim) dl->AddCircleFilled(b, r, fill, 20);
					else for (int k = 0; k < 4; k++) {
						const float y0 = b.y + r - (k + 1) * r * 0.5f, y1 = b.y + r - k * r * 0.5f;
						dl->PushClipRect(ImVec2(b.x - r - 1.0f, y0), ImVec2(b.x + r + 1.0f, y1), true);
						dl->AddCircleFilled(b, r, ramp[k], 20);
						dl->PopClipRect();
					}
					dl->AddTriangleFilled(ImVec2(b.x - r * 0.72f, b.y - r * 0.7f), ImVec2(b.x + r * 0.72f, b.y - r * 0.7f), ImVec2(b.x, b.y - r * 1.75f),
						dim ? fill : ramp[3]);
					dl->AddCircle(b, r, line, 20, 1.3f);
					break;
				}
				case InteractionMode::EditArmature: {   // a bone as Blender draws it in edit mode: a diamond with joints
					const float r = s * 0.5f;
					const ImVec2 a(c.x - r * 0.6f, c.y + r * 0.6f), b(c.x + r * 0.6f, c.y - r * 0.6f);
					const ImVec2 m1(c.x - r * 0.2f, c.y - r * 0.05f), m2(c.x + r * 0.05f, c.y + r * 0.2f);
					const ImVec2 quad[4] = { a, m1, b, m2 };
					dl->AddConvexPolyFilled(quad, 4, fill);
					dl->AddPolyline(quad, 4, line, ImDrawFlags_Closed, 1.3f);
					dl->AddCircleFilled(a, s * 0.1f, line, 8);
					dl->AddCircleFilled(b, s * 0.1f, line, 8);
					break;
				}
				case InteractionMode::Scatter: {   // stones laid in a ring
					const float r = s * 0.44f;
					dl->AddCircle(c, r, (line & 0x00FFFFFF) | 0x90000000, 22, 1.2f);
					const ImVec2 at[4] = { ImVec2(-0.35f, 0.2f), ImVec2(0.3f, 0.38f), ImVec2(0.1f, -0.35f), ImVec2(-0.55f, -0.45f) };
					const float size[4] = { 0.27f, 0.2f, 0.24f, 0.15f };
					for (int i = 0; i < 4; i++) dl->AddNgonFilled(ImVec2(c.x + at[i].x * r, c.y + at[i].y * r), size[i] * s, line, 5 + i % 2);
					break;
				}
				case InteractionMode::HairComb: {   // a comb
					const float r = s * 0.44f;
					dl->AddRectFilled(ImVec2(c.x - r, c.y - r * 0.6f), ImVec2(c.x + r, c.y - r * 0.15f), line, 2.0f);
					for (int k = -3; k <= 3; k++) dl->AddLine(ImVec2(c.x + k * r * 0.3f, c.y - r * 0.2f), ImVec2(c.x + k * r * 0.3f, c.y + r * 0.7f), line, 1.3f);
					break;
				}
				default: break;
			}
		}

		// The mode button: picture, name and an arrow; true when clicked
		bool ModeButton(InteractionMode mode, bool enabled) {
			const ModeInfo& info = kModes[static_cast<int>(mode)];
			const float height = ImGui::GetFrameHeight() + 4.0f;
			const float width = height + ImGui::CalcTextSize(info.Name).x + 30.0f;
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const bool clicked = ImGui::InvisibleButton("Mode##ModeButton", ImVec2(width, height));
			const bool hovered = ImGui::IsItemHovered() && enabled;
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const ImVec2 end(pos.x + width, pos.y + height);
			dl->AddRectFilled(pos, end, hovered ? IM_COL32(62, 62, 68, 255) : IM_COL32(44, 44, 48, 255), kRounding - 2.0f);
			dl->AddRectFilled(ImVec2(pos.x, pos.y + 3.0f), ImVec2(pos.x + 3.0f, end.y - 3.0f), info.Accent, 2.0f);
			DrawModeIcon(dl, mode, ImVec2(pos.x + height * 0.5f + 3.0f, pos.y + height * 0.5f), height * 0.62f, info.Accent, !enabled);
			const float textY = pos.y + (height - ImGui::GetTextLineHeight()) * 0.5f;
			dl->AddText(ImVec2(pos.x + height + 4.0f, textY), enabled ? IM_COL32(235, 235, 235, 255) : IM_COL32(130, 130, 130, 255), info.Name);
			// Down arrow
			const ImVec2 arrow(end.x - 13.0f, pos.y + height * 0.5f);
			dl->AddTriangleFilled(ImVec2(arrow.x - 4.0f, arrow.y - 2.0f), ImVec2(arrow.x + 4.0f, arrow.y - 2.0f), ImVec2(arrow.x, arrow.y + 3.0f),
				IM_COL32(180, 180, 180, 255));
			return clicked && enabled;
		}

		// A row of the mode menu: picture, name, shortcut; when it can't be entered, why
		bool ModeEntry(InteractionMode mode, bool current, bool allowed) {
			const ModeInfo& info = kModes[static_cast<int>(mode)];
			ImGui::PushID(static_cast<int>(mode));
			const float height = allowed ? 30.0f : 44.0f;
			static float width = 0.0f;   // the longest reason fits
			if (width == 0.0f) for (const ModeInfo& m : kModes) width = std::max({ width, 300.0f, ImGui::CalcTextSize(m.Unavailable).x + 48.0f });
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const bool clicked = ImGui::InvisibleButton((std::string(info.Name) + "##Entry").c_str(), ImVec2(width, height)) && allowed;
			const bool hovered = ImGui::IsItemHovered();
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const ImVec2 end(pos.x + width, pos.y + height);
			if (current) dl->AddRectFilled(pos, end, IM_COL32(55, 75, 110, 255), 5.0f);
			else if (hovered && allowed) dl->AddRectFilled(pos, end, IM_COL32(60, 60, 66, 255), 5.0f);
			DrawModeIcon(dl, mode, ImVec2(pos.x + 18.0f, pos.y + 15.0f), 20.0f, info.Accent, !allowed);
			dl->AddText(ImVec2(pos.x + 36.0f, pos.y + 15.0f - ImGui::GetTextLineHeight() * 0.5f),
				allowed ? IM_COL32(235, 235, 235, 255) : IM_COL32(125, 125, 125, 255), info.Name);
			if (*info.Shortcut) {
				const float w = ImGui::CalcTextSize(info.Shortcut).x;
				dl->AddText(ImVec2(end.x - w - 10.0f, pos.y + 15.0f - ImGui::GetTextLineHeight() * 0.5f), IM_COL32(140, 140, 140, 255), info.Shortcut);
			}
			if (!allowed) dl->AddText(ImVec2(pos.x + 36.0f, pos.y + 25.0f), IM_COL32(150, 120, 90, 255), info.Unavailable);
			ImGui::PopID();
			return clicked;
		}
	}

	void ViewportModeSelector::Draw(SculptSession& session, ScatterTool& scatter, Entity active, const ViewportRect& viewport, bool enabled) {
		m_Over = false;
		if (viewport.Size().x < 300.0f || viewport.Size().y < 120.0f) return;
		m_WrapX = viewport.Max.x - 150.0f;   // the navigation gizmo is on the right

		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->ChannelsSplit(2);
		draw->ChannelsSetCurrent(1);
		const ImVec2 origin(viewport.Min.x + 10.0f, viewport.Min.y + 10.0f);
		ImGui::SetCursorScreenPos(ImVec2(origin.x + kPadding, origin.y + kPadding));
		ImGui::PushID("##ViewportMode");

		// Row 1: the mode, and what it works on
		const InteractionMode mode = session.GetMode();
		if (ModeButton(mode, enabled)) ImGui::OpenPopup("Mode");
		Tip("Interaction mode: Object, Sculpt (terrains), Pose (rigged models), Paint Vertex Groups (any mesh: where hair grows, what cloth is pinned, the weights of a skin), Edit Armature, Scatter Brush (paints objects) or Hair Comb (hair on a mesh)");
		ImVec2 end = ImGui::GetItemRectMax();

		ImGui::BeginDisabled(!enabled);
		if (session.IsSculpting()) {
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(Terrain::Brushes::Info(session.GetBrushType()).Name);
			end.x = std::max(end.x, ImGui::GetItemRectMax().x);
		}
		else if (mode == InteractionMode::EditArmature) {
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
			ImGui::BeginGroup();
			ImGui::AlignTextToFramePadding();
			if (active && active.HasComponent<ArmatureComponent>()) {
				const auto& arm = active.GetComponent<ArmatureComponent>();
				if (arm.ActiveBone >= 0 && arm.ActiveBone < static_cast<int>(arm.Bones.size())) ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.4f, 1.0f), "%s", arm.Bones[static_cast<size_t>(arm.ActiveBone)].Name.c_str());
			}
			ImGui::SameLine(0.0f, 12.0f);
			UI::Checkbox("X-Axis Mirror", &ArmatureEditTool::MirrorX());
			Tip("Drag a joint (a bone's head or tail) to move it, the blue dot (or Ctrl+R) to roll the bone, Shift+N to recalculate rolls. With X-Axis Mirror, a .L / Left bone's partner .R / Right moves the same way, mirrored");
			ImGui::EndGroup();
			end.x = std::max(end.x, ImGui::GetItemRectMax().x);
		}
		else if (session.IsWeightPainting()) {
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
			DrawWeightHeader();
			end.x = std::max(end.x, ImGui::GetItemRectMax().x);
		}
		else if (session.IsHairCombing()) {
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(HairCombToolbar::ToolName(HairCombSession::Get()));
			end.x = std::max(end.x, ImGui::GetItemRectMax().x);
		}

		// Row 2: the settings of the brush (Sculpt, like Blender's tool header) or what is posed (Pose)
		ImVec2 settingsMin(0.0f, 0.0f), settingsMax(0.0f, 0.0f);
		if (session.IsSculpting() || session.IsPosing() || session.IsWeightPainting() || session.IsScattering() || session.IsHairCombing()) {
			settingsMin = ImVec2(origin.x, end.y + kPadding + 6.0f);
			ImGui::SetCursorScreenPos(ImVec2(settingsMin.x + kPadding, settingsMin.y + kPadding));
			ImGui::BeginGroup();
			if (session.IsSculpting()) DrawBrushSettings(session);
			else if (session.IsWeightPainting()) DrawWeightSettings();
			else if (session.IsScattering()) scatter.DrawSettings();
			else if (session.IsHairCombing()) { if (HairCombToolbar::DrawSettings(HairCombSession::Get(), m_WrapX)) session.SetMode(InteractionMode::Object, active); }
			else DrawPoseInfo(active);
			ImGui::EndGroup();
			settingsMax = ImVec2(ImGui::GetItemRectMax().x + kPadding, ImGui::GetItemRectMax().y + kPadding);
		}
		ImGui::EndDisabled();

		bool popup = false;
		if (UI::ContextMenu::Begin("Mode")) {
			popup = true;
			UI::ContextMenu::Section("Interaction Mode");
			ImGui::Separator();
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));   // (its rows are tall already)
			for (int i = 0; i < static_cast<int>(InteractionMode::Count); i++) {
				const InteractionMode entry = static_cast<InteractionMode>(i);
				if (ModeEntry(entry, entry == mode, SculptSession::CanEnter(entry, active))) {
					session.SetMode(entry, active);
					ImGui::CloseCurrentPopup();
				}
			}
			ImGui::PopStyleVar();
			UI::ContextMenu::End();
		}
		ImGui::PopID();

		draw->ChannelsSetCurrent(0);
		const ImVec2 max(end.x + kPadding, end.y + kPadding);
		Box(draw, origin, max);
		const bool settings = settingsMax.x > settingsMin.x;
		if (settings) Box(draw, settingsMin, settingsMax);
		draw->ChannelsMerge();
		m_Over = popup || ImGui::IsMouseHoveringRect(origin, max) || (settings && ImGui::IsMouseHoveringRect(settingsMin, settingsMax));
		m_Bottom = settings ? settingsMax.y : max.y;
	}

	void ViewportModeSelector::DrawPoseInfo(Entity active) {
		PoseSession& pose = PoseSession::Get();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(active && active.HasComponent<TagComponent>() ? active.GetComponent<TagComponent>().Tag.c_str() : "");
		ImGui::SameLine(0.0f, 8.0f);
		ImGui::TextDisabled(">");
		ImGui::SameLine(0.0f, 8.0f);
		if (pose.GetActiveBone() >= 0) ImGui::TextColored(ImVec4(0.6f, 0.8f, 1.0f, 1.0f), "%s", pose.BoneName(pose.GetActiveBone()).c_str());
		else ImGui::TextDisabled("click a bone");
		ImGui::SameLine(0.0f, 12.0f);
		ImGui::TextDisabled("%d / %d selected", static_cast<int>(pose.GetSelected().size()), static_cast<int>(pose.GetBones().size()));
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("A: all, Alt+A: none, Shift+click: add\nG / R / S pose, Alt+G / R / S clear, I key, Alt+I delete key\n[ / ]: parent / child bone, Ctrl+Tab: Object mode");
	}

	void ViewportModeSelector::DrawBrushSettings(SculptSession& session) {
		using namespace Terrain;
		BrushSettings& brush = session.GetBrush();
		auto next = [](float width) { ImGui::SameLine(0.0f, 8.0f); ImGui::SetNextItemWidth(width); };

		ImGui::SetNextItemWidth(100.0f);
		ImGui::DragFloat("##Radius", &brush.Radius, 0.05f, 0.05f, 10000.0f, "Radius %.2f");
		Tip("Radius in terrain units ([ and ], or hold F and move the mouse sideways)");
		next(120.0f);
		UI::SliderFloat("##Strength", &brush.Strength, 0.0f, 1.0f, "Strength %.2f");
		Tip("Strength (Shift+[ and ], or hold F and move the mouse up and down)");
		next(115.0f);
		UI::SliderFloat("##Hardness", &brush.Hardness, 0.0f, 0.95f, "Hardness %.2f");
		Tip("How much of the brush has the full effect before it fades: the inner ring");
		next(110.0f);
		if (ImGui::BeginCombo("##Falloff", Brushes::FalloffName(brush.Falloff))) {
			for (int i = 0; i < static_cast<int>(BrushFalloff::Count); i++) {
				const BrushFalloff falloff = static_cast<BrushFalloff>(i);
				if (ImGui::Selectable(Brushes::FalloffName(falloff), falloff == brush.Falloff)) brush.Falloff = falloff;
			}
			ImGui::EndCombo();
		}
		Tip("How the effect fades towards the edge of the brush");

		switch (brush.Type) {
			case BrushType::Noise:
				next(120.0f);
				ImGui::DragFloat("##NoiseScale", &brush.NoiseScale, 0.001f, 0.001f, 10.0f, "Noise Scale %.3f");
				Tip("Bumps per unit: small values, big bumps");
				break;
			case BrushType::Layer:
			case BrushType::Stamp:
				next(110.0f);
				ImGui::DragFloat("##Height", &brush.Height, 0.05f, 0.01f, 10000.0f, "Height %.2f");
				Tip(brush.Type == BrushType::Layer ? "How thick the layer is" : "How high the white of the texture stands");
				break;
			case BrushType::Terrace:
				next(110.0f);
				ImGui::DragFloat("##Step", &brush.TerraceStep, 0.05f, 0.01f, 1000.0f, "Step %.2f");
				Tip("Height of a step");
				next(120.0f);
				UI::SliderFloat("##Sharpness", &brush.TerraceSharpness, 0.0f, 1.0f, "Sharpness %.2f");
				Tip("Flat steps with steep risers at 1");
				break;
			case BrushType::ThermalErosion:
				next(120.0f);
				UI::SliderFloat("##Talus", &brush.TalusAngle, 5.0f, 80.0f, "Talus %.0f deg");
				Tip("Steepest slope that holds: steeper ones slide down");
				break;
			case BrushType::HydraulicErosion:
				next(100.0f);
				UI::SliderInt("##Drops", &brush.ErosionDrops, 1, 1000, "Drops %d");
				Tip("Rain drops per dab");
				break;
			default:
				break;
		}
		// What is on besides the brush
		auto mark = [](const char* text, const char* about) {
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::AlignTextToFramePadding();
			ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.22f, 1.0f), "%s", text);
			Tip(about);
		};
		if (session.Symmetry.Count() > 1) mark("Mirror", "Every stroke is copied (X, or Symmetry in the properties of the terrain)");
		if (session.Steady) mark("Steady", "The brush follows the mouse on a string");
	}


	// Row 1 in Weight Paint: the tool in use
	void ViewportModeSelector::DrawWeightHeader() {
		static const char* kTools[] = { "Draw", "Blur", "Average", "Smear", "Gradient", "Sample" };
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(kTools[static_cast<int>(WeightPaintSession::Get().GetTool())]);
	}

	// Row 2 in Weight Paint: Blender's tool header (weight, radius, strength, blend, falloff, options)
	void ViewportModeSelector::DrawWeightSettings() {
		WeightPaintSession& wp = WeightPaintSession::Get();
		WeightBrush& brush = wp.Brush();
		// On the same line while it fits left of the navigation gizmo, else on the next one
		const float wrapX = m_WrapX;
		auto place = [wrapX](float width) {
			ImGui::SameLine(0.0f, 8.0f);
			if (ImGui::GetCursorScreenPos().x + width > wrapX) ImGui::NewLine();
		};
		auto next = [&](float width) { place(width); ImGui::SetNextItemWidth(width); };
		const WeightTool tool = wp.GetTool();

		// The group painted (the bone it follows)
		ImGui::SetNextItemWidth(200.0f);
		const int active = wp.GetActiveGroup();
		const std::string current = active >= 0 ? wp.GroupName(active) : std::string("(no groups)");
		if (ImGui::BeginCombo("##WeightGroup", current.c_str(), ImGuiComboFlags_HeightLarge)) {
			static char filter[64] = "";
			ImGui::SetNextItemWidth(-1.0f);
			if (ImGui::IsWindowAppearing()) { filter[0] = 0; ImGui::SetKeyboardFocusHere(); }
			ImGui::InputTextWithHint("##GroupFilter", "Search groups", filter, sizeof(filter));
			std::string lower(filter);
			std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
			for (int g = 0; g < wp.GroupCount(); g++) {
				std::string name = wp.GroupName(g), key = name;
				std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
				if (!lower.empty() && key.find(lower) == std::string::npos) continue;
				if (ImGui::Selectable((name + "##" + std::to_string(g)).c_str(), g == active)) wp.SetActiveGroup(g);
			}
			ImGui::EndCombo();
		}
		Tip("Vertex group painted (Ctrl+click a bone in the viewport to pick its group)");
		SkinWeightsComponent* skin = wp.Weights();
		const Entity of = wp.GetEntity();
		static char name[64] = "";
		place(28.0f);
		if (ImGui::Button("+##newgroup", ImVec2(28.0f, 0))) { std::snprintf(name, sizeof(name), "Group"); ImGui::OpenPopup("NewGroup"); }
		Tip("A new vertex group");
		if (skin && ImGui::BeginPopup("NewGroup")) {
			if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(180.0f);
			const bool enter = ImGui::InputText("##name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
			ImGui::SameLine();
			if ((ImGui::Button("Create") || enter) && name[0]) {
				WeightPaintSession::MakeGroup(of, Anim::FreeGroupName(skin->Weights, name));
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
		place(50.0f);
		if (ImGui::Button("Group")) ImGui::OpenPopup("GroupActions");
		if (skin && active >= 0 && ImGui::BeginPopup("GroupActions")) {
			ImGui::SetNextItemWidth(180.0f);
			if (ImGui::IsWindowAppearing()) std::snprintf(name, sizeof(name), "%s", current.c_str());
			if (ImGui::InputText("Name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue) && name[0] && current != name) {
				skin->Weights.RenameGroup(active, Anim::FreeGroupName(skin->Weights, name));
				skin->Changed();
				ImGui::CloseCurrentPopup();
			}
			ImGui::Separator();
			const auto each = [&](auto&& f) {
				if (skin->IsLocked(active)) return;
				Anim::GroupLayer values = Anim::ReadGroup(skin->Weights, active);
				for (auto& mesh : values) for (float& w : mesh) w = f(w);
				Anim::WriteGroup(skin->Weights, active, values);
				skin->Changed();
			};
			char fill[48];
			std::snprintf(fill, sizeof(fill), "Fill With %.2f", brush.Weight);
			if (ImGui::MenuItem(fill)) each([&](float) { return brush.Weight; });
			if (ImGui::MenuItem("Clear")) each([](float) { return 0.0f; });
			if (ImGui::MenuItem("Invert")) each([](float w) { return 1.0f - w; });
			ImGui::Separator();
			ImGui::TextDisabled("Height, slope, noise and the rest: Properties > Vertex Groups");
			ImGui::EndPopup();
		}
		next(110.0f);
		UI::SliderFloat("##Weight", &brush.Weight, 0.0f, 1.0f, "Weight %.3f");
		Tip("Weight the brush paints (Draw, Gradient). Sample tool: click to take it from the mesh");
		next(100.0f);
		ImGui::DragFloat("##WRadius", &brush.Radius, 0.5f, 2.0f, 1000.0f, "Radius %.0f px");
		Tip("Radius in pixels ([ and ])");
		next(120.0f);
		UI::SliderFloat("##WStrength", &brush.Strength, 0.0f, 1.0f, "Strength %.2f");
		Tip("Strength (Shift+[ and ])");
		if (tool == WeightTool::Draw || tool == WeightTool::Gradient) {
			static const char* kBlends[] = { "Mix", "Add", "Subtract", "Lighten", "Darken", "Multiply" };
			next(95.0f);
			int blend = static_cast<int>(brush.Blend);
			if (ImGui::Combo("##WBlend", &blend, kBlends, IM_ARRAYSIZE(kBlends))) brush.Blend = static_cast<WeightBlend>(blend);
			Tip("How the weight is put on: Ctrl while painting subtracts");
		}
		if (tool != WeightTool::Gradient && tool != WeightTool::Sample) {
			static const char* kFalloffs[] = { "Smooth", "Sphere", "Linear", "Sharp", "Constant" };
			next(95.0f);
			int falloff = static_cast<int>(brush.Falloff);
			if (ImGui::Combo("##WFalloff", &falloff, kFalloffs, IM_ARRAYSIZE(kFalloffs))) brush.Falloff = static_cast<WeightFalloff>(falloff);
			Tip("How the effect fades towards the edge of the brush");
		}
		if (tool == WeightTool::Gradient) {
			place(70.0f);
			UI::Checkbox("Radial", &brush.RadialGradient);
			Tip("From the start point outwards (else along the line)");
		}
		place(125.0f);
		UI::Checkbox("Auto Normalize", &wp.AutoNormalize);
		Tip("Every vertex keeps its weights adding up to 1 (locked groups stay as they are)");
		place(85.0f);
		UI::Checkbox("X Mirror", &wp.MirrorX);
		Tip("Paints the other side too: the mirrored vertex, in the group of the other side (Left/Right, .L/.R...)");
		place(50.0f);
		if (ImGui::Button("Done")) { SculptSession::Get().FinishPainting(); return; }
		Tip("Back to what uses the group");
		place(50.0f);
		if (ImGui::Button("More")) ImGui::OpenPopup("WeightMore");
		if (ImGui::BeginPopup("WeightMore")) {
			UI::Checkbox("Front Faces Only", &brush.FrontFacesOnly);
			UI::Checkbox("Projected Falloff", &brush.Projected);
			Tip("Falloff by distance on the screen (else a sphere around the point under the mouse)");
			UI::Checkbox("Accumulate", &brush.Accumulate);
			Tip("Dabs of one stroke build up (else a stroke stops at what one dab gives)");
			UI::Checkbox("Zero Weights Black", &wp.ShowZeroBlack);
			Tip("Vertices out of the group in black");
			ImGui::SetNextItemWidth(140.0f);
			UI::SliderFloat("Spacing", &brush.Spacing, 0.02f, 1.0f, "%.2f");
			ImGui::EndPopup();
		}
	}

}
