#include "stpch.h"
#include "WeightPaintTool.h"

#include "Editor/WeightPaint/WeightPaintSession.h"
#include "Scene/Components.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr int kMaxDabsPerFrame = 48;
		constexpr float kBonePickPixels = 7.0f;

		float SegmentDistance(const glm::vec2& p, const glm::vec2& a, const glm::vec2& b) {
			const glm::vec2 ab = b - a;
			const float len2 = glm::dot(ab, ab);
			const float t = len2 > 1e-6f ? std::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
			return glm::length(p - (a + ab * t));
		}

		WeightPaintSession::DabArea Area(const ViewportProjection& projection) {
			WeightPaintSession::DabArea area;
			area.ViewProjection = projection.GetProjection() * projection.GetView();
			area.ViewportMin = projection.GetRect().Min;
			area.ViewportSize = projection.GetRect().Size();
			area.ViewDirection = projection.ViewForward();
			area.CameraPosition = glm::vec3(glm::inverse(projection.GetView())[3]);
			area.Orthographic = projection.IsOrthographic();
			return area;
		}
	}

	void WeightPaintTool::Cancel(WeightPaintSession& session) {
		if (m_Stroking) session.EndStroke();
		m_Stroking = false;
		m_Gradient = false;
	}

	void WeightPaintTool::Update(WeightPaintSession& session, const ViewportProjection& projection, bool canStart) {
		const ImGuiIO& io = ImGui::GetIO();
		if ((canStart || m_Stroking) && !io.WantTextInput) HandleKeys(session);
		DrawBones(session, projection);

		const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
		const WeightTool tool = session.GetTool();
		const bool invert = io.KeyCtrl;

		if (m_Stroking && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			session.EndStroke();
			m_Stroking = false;
			m_Gradient = false;
		}

		if (!m_Stroking && canStart && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
			// Ctrl+click on a bone: its group becomes the one painted
			const int bone = io.KeyCtrl ? BoneUnder(session, projection, mouse) : -1;
			if (bone >= 0) {
				const auto lines = session.BoneLines();
				if (SkinWeightsComponent* skin = session.Weights()) {
					const int group = skin->Weights.FindGroup(lines[static_cast<size_t>(bone)].Name);
					if (group >= 0) session.SetActiveGroup(group);
					else {
						// A bone without a group: one for it (as Blender does when painting a new bone)
						skin->Weights.AddGroup(lines[static_cast<size_t>(bone)].Name);
						skin->Locked.resize(skin->Weights.Groups.size(), 0);
						session.SetActiveGroup(static_cast<int>(skin->Weights.Groups.size()) - 1);
						skin->Changed();
					}
				}
			}
			else if (tool == WeightTool::Sample) {
				const auto ray = projection.ScreenToRay(mouse);
				if (const auto hit = session.Raycast(ray.Origin, ray.Direction)) {
					if (io.KeyShift) { const int g = session.StrongestGroupAt(*hit); if (g >= 0) session.SetActiveGroup(g); }
					else session.Brush().Weight = session.WeightAt(*hit, session.GetActiveGroup());
				}
			}
			else if (tool == WeightTool::Gradient) {
				if (projection.GetRect().Contains(mouse)) {
					session.BeginStroke();
					m_Stroking = true;
					m_Gradient = true;
					m_GradientStart = mouse;
				}
			}
			else {
				// The stroke starts anywhere on the image; it paints where it passes over the mesh
				if (projection.GetRect().Contains(mouse)) {
					session.BeginStroke();
					m_Stroking = true;
					m_LastDab = mouse;
					DabAt(session, projection, mouse, glm::vec2(0.0f), invert);
				}
			}
		}
		else if (m_Stroking && m_Gradient) {
			session.Gradient(Area(projection), m_GradientStart, mouse);
		}
		else if (m_Stroking) {
			const float step = std::max(session.Brush().Spacing, 0.02f) * std::max(session.Brush().Radius, 1.0f);
			float distance = glm::length(mouse - m_LastDab);
			if (distance >= step) {
				const glm::vec2 direction = (mouse - m_LastDab) / distance;
				int dabs = 0;
				for (; distance >= step && dabs < kMaxDabsPerFrame; distance -= step, dabs++) {
					m_LastDab += direction * step;
					DabAt(session, projection, m_LastDab, direction * step, invert);
				}
				if (dabs == kMaxDabsPerFrame) m_LastDab = mouse;
			}
		}

		ImDrawList* draw = ImGui::GetWindowDrawList();
		if (m_Gradient && m_Stroking) {
			draw->AddLine(ToImVec2(m_GradientStart), ToImVec2(mouse), IM_COL32(255, 255, 255, 220), 1.6f);
			draw->AddCircleFilled(ToImVec2(m_GradientStart), 4.0f, IM_COL32(255, 90, 60, 255));
			draw->AddCircleFilled(ToImVec2(mouse), 4.0f, IM_COL32(60, 90, 255, 255));
		}
		else if ((canStart || m_Stroking) && projection.GetRect().Contains(mouse) && tool != WeightTool::Gradient)
			DrawCursor(session, mouse, invert && tool == WeightTool::Draw);
	}

	bool WeightPaintTool::DabAt(WeightPaintSession& session, const ViewportProjection& projection, const glm::vec2& pixel, const glm::vec2& motion, bool invert) {
		const auto ray = projection.ScreenToRay(pixel);
		const auto hit = session.Raycast(ray.Origin, ray.Direction);
		if (!hit) return false;
		WeightPaintSession::DabArea area = Area(projection);
		area.Center = hit->World;
		area.Screen = pixel;
		area.StrokeDirection = motion;
		area.Invert = invert;
		// The radius in pixels as a distance at the depth of the point
		const auto a = projection.WorldToScreen(hit->World);
		const auto b = projection.WorldToScreen(hit->World + projection.ViewRight());
		const float perUnit = a && b ? glm::length(*b - *a) : 0.0f;
		area.WorldRadius = perUnit > 1e-6f ? session.Brush().Radius / perUnit : 0.0f;
		session.Dab(area);
		return true;
	}

	int WeightPaintTool::BoneUnder(WeightPaintSession& session, const ViewportProjection& projection, const glm::vec2& mouse) const {
		const auto lines = session.BoneLines();
		int best = -1;
		float bestDistance = kBonePickPixels;
		for (size_t i = 0; i < lines.size(); i++) {
			const auto a = projection.WorldToScreen(lines[i].Head), b = projection.WorldToScreen(lines[i].Tail);
			if (!a || !b) continue;
			const float d = SegmentDistance(mouse, *a, *b);
			if (d < bestDistance) { bestDistance = d; best = static_cast<int>(i); }
		}
		return best;
	}

	void WeightPaintTool::DrawBones(WeightPaintSession& session, const ViewportProjection& projection) const {
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const std::string active = session.GroupName(session.GetActiveGroup());
		for (const auto& line : session.BoneLines()) {
			const auto a = projection.WorldToScreen(line.Head), b = projection.WorldToScreen(line.Tail);
			if (!a || !b) continue;
			const bool on = line.Name == active;
			draw->AddLine(ToImVec2(*a), ToImVec2(*b), on ? IM_COL32(120, 230, 255, 255) : IM_COL32(20, 20, 20, 150), on ? 3.0f : 1.6f);
			draw->AddCircleFilled(ToImVec2(*a), on ? 3.5f : 2.0f, on ? IM_COL32(120, 230, 255, 255) : IM_COL32(30, 30, 30, 170));
		}
	}

	void WeightPaintTool::DrawCursor(const WeightPaintSession& session, const glm::vec2& mouse, bool invert) const {
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const float radius = session.Brush().Radius;
		const ImU32 color = invert ? IM_COL32(255, 140, 120, 230) : IM_COL32(235, 235, 235, 230);
		draw->AddCircle(ToImVec2(mouse), radius, color, 48, 1.6f);
		draw->AddCircle(ToImVec2(mouse), radius * std::clamp(session.Brush().Strength, 0.05f, 1.0f), (color & 0x00FFFFFF) | 0x70000000, 48, 1.0f);
		draw->AddCircleFilled(ToImVec2(mouse), 2.0f, color);
	}

	void WeightPaintTool::HandleKeys(WeightPaintSession& session) {
		WeightBrush& brush = session.Brush();
		const bool shift = ImGui::GetIO().KeyShift;
		auto change = [&](int direction) {
			if (shift) brush.Strength = std::clamp(brush.Strength + 0.05f * static_cast<float>(direction), 0.0f, 1.0f);
			else brush.Radius = std::clamp(brush.Radius * (direction > 0 ? 1.15f : 1.0f / 1.15f), 2.0f, 1000.0f);
		};
		if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) change(-1);
		if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) change(+1);
	}

}
