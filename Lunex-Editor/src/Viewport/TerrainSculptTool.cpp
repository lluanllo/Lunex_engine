#include "stpch.h"
#include "TerrainSculptTool.h"

#include "Editor/Sculpt/SculptSession.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		using Terrain::BrushType;

		constexpr int kCursorSegments = 48;
		constexpr double kAirbrushInterval = 1.0 / 20.0;   // seconds between dabs while the mouse holds still
		constexpr int kMaxDabsPerFrame = 64;

		// Brushes that keep working where the mouse holds still
		bool IsAirbrush(BrushType type) {
			return type == BrushType::Smooth || type == BrushType::Flatten || type == BrushType::Level || type == BrushType::Terrace ||
				type == BrushType::ThermalErosion || type == BrushType::HydraulicErosion;
		}
	}

	void TerrainSculptTool::Update(Scene& scene, Entity terrain, SculptSession& session, const ViewportProjection& projection, bool canStart) {
		Terrain::Heightfield& heights = terrain.GetComponent<TerrainComponent>().Heights;
		Frame frame;
		frame.World = scene.GetWorldTransform(terrain);
		frame.ToLocal = glm::inverse(frame.World);

		const ImGuiIO& io = ImGui::GetIO();
		if ((canStart || m_Stroking) && !io.WantTextInput) HandleKeys(session);

		// Shift smooths with the radius of the brush in use
		const BrushType type = io.KeyShift ? BrushType::Smooth : session.GetBrushType();
		Terrain::BrushSettings settings = session.Settings(type);
		if (io.KeyShift) settings.Radius = session.GetBrush().Radius;
		const Terrain::BrushInfo& info = Terrain::Brushes::Info(type);
		const bool invert = io.KeyCtrl && info.Invertible;

		const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
		const std::optional<glm::vec3> hit = Pick(heights, frame, projection, mouse);
		const double now = ImGui::GetTime();

		if (m_Stroking && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Stroking = false;
		if (!m_Stroking && canStart && hit && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
			m_Stroking = true;
			m_StrokeHeight = hit->y;
			m_LastDab = glm::vec2(hit->x, hit->z);
			m_LastMouseY = mouse.y;
			if (info.FollowsCursor) Dab(heights, settings, m_LastDab, invert, 0.0f);
		}
		else if (m_Stroking && !info.FollowsCursor) {
			// Grab: the ground where the stroke started follows the mouse up and down
			const float perUnit = PixelsPerUnit(frame, projection, glm::vec3(m_LastDab.x, heights.HeightAt(m_LastDab), m_LastDab.y));
			const float dy = m_LastMouseY - mouse.y;
			m_LastMouseY = mouse.y;
			if (perUnit > 1e-3f && dy != 0.0f) Dab(heights, settings, m_LastDab, false, dy / perUnit);
		}
		else if (m_Stroking && hit) {
			const glm::vec2 target(hit->x, hit->z);
			const float step = std::max(settings.Spacing, 0.02f) * std::max(settings.Radius, 1e-3f);
			float distance = glm::length(target - m_LastDab);
			int dabs = 0;
			if (distance >= step) {
				const glm::vec2 direction = (target - m_LastDab) / distance;
				for (; distance >= step && dabs < kMaxDabsPerFrame; distance -= step, dabs++) {
					m_LastDab += direction * step;
					Dab(heights, settings, m_LastDab, invert, 0.0f);
				}
				if (dabs == kMaxDabsPerFrame) m_LastDab = target;   // a jump across the terrain
			}
			if (dabs == 0 && IsAirbrush(type) && now - m_LastDabTime >= kAirbrushInterval) Dab(heights, settings, target, invert, 0.0f);
		}

		if (m_Stroking && !info.FollowsCursor)
			DrawCursor(heights, frame, projection, glm::vec3(m_LastDab.x, heights.HeightAt(m_LastDab), m_LastDab.y), settings.Radius, settings.Strength, invert);
		else if (hit && (canStart || m_Stroking))
			DrawCursor(heights, frame, projection, *hit, settings.Radius, settings.Strength, invert);
	}

	void TerrainSculptTool::Dab(Terrain::Heightfield& heights, const Terrain::BrushSettings& settings, const glm::vec2& center, bool invert, float grab) {
		Terrain::BrushDab dab;
		dab.Center = center;
		dab.Invert = invert;
		dab.StrokeHeight = m_StrokeHeight;
		dab.GrabDelta = grab;
		dab.Seed = m_Seed++;
		Terrain::Brushes::Apply(heights, settings, dab);
		m_LastDabTime = ImGui::GetTime();
	}

	std::optional<glm::vec3> TerrainSculptTool::Pick(const Terrain::Heightfield& heights, const Frame& frame, const ViewportProjection& projection, const glm::vec2& mouse) const {
		if (!projection.GetRect().Contains(mouse)) return std::nullopt;
		const ViewportProjection::Ray ray = projection.ScreenToRay(mouse);
		const glm::vec3 origin = glm::vec3(frame.ToLocal * glm::vec4(ray.Origin, 1.0f));
		const glm::vec3 direction = glm::vec3(frame.ToLocal * glm::vec4(ray.Direction, 0.0f));
		return heights.Raycast(origin, direction);
	}

	float TerrainSculptTool::PixelsPerUnit(const Frame& frame, const ViewportProjection& projection, const glm::vec3& local) const {
		const auto a = projection.WorldToScreen(glm::vec3(frame.World * glm::vec4(local, 1.0f)));
		const auto b = projection.WorldToScreen(glm::vec3(frame.World * glm::vec4(local + glm::vec3(0.0f, 1.0f, 0.0f), 1.0f)));
		return a && b ? glm::length(*b - *a) : 0.0f;
	}

	void TerrainSculptTool::DrawCursor(const Terrain::Heightfield& heights, const Frame& frame, const ViewportProjection& projection,
		const glm::vec3& center, float radius, float strength, bool invert) const {
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImU32 color = invert ? IM_COL32(255, 140, 120, 230) : IM_COL32(235, 235, 235, 230);
		const ImU32 inner = invert ? IM_COL32(255, 140, 120, 110) : IM_COL32(235, 235, 235, 110);
		// The outline follows the ground; the inner ring shows the strength
		auto ring = [&](float r, ImU32 c, float thickness) {
			ImVec2 points[kCursorSegments];
			int count = 0;
			for (int i = 0; i < kCursorSegments; i++) {
				const float a = 6.2831853f * static_cast<float>(i) / kCursorSegments;
				const glm::vec2 xz = glm::vec2(center.x, center.z) + glm::vec2(std::cos(a), std::sin(a)) * r;
				const glm::vec3 local(xz.x, heights.HeightAt(xz), xz.y);
				const auto screen = projection.WorldToScreen(glm::vec3(frame.World * glm::vec4(local, 1.0f)));
				if (!screen) return;
				points[count++] = ImVec2(screen->x, screen->y);
			}
			draw->AddPolyline(points, count, c, ImDrawFlags_Closed, thickness);
		};
		ring(radius, color, 1.6f);
		ring(radius * std::clamp(strength, 0.05f, 1.0f), inner, 1.0f);
		if (const auto dot = projection.WorldToScreen(glm::vec3(frame.World * glm::vec4(center, 1.0f))))
			draw->AddCircleFilled(ImVec2(dot->x, dot->y), 2.0f, color);
	}

	void TerrainSculptTool::HandleKeys(SculptSession& session) {
		Terrain::BrushSettings& brush = session.GetBrush();
		const bool shift = ImGui::GetIO().KeyShift;
		auto change = [&](int direction) {
			if (shift) brush.Strength = std::clamp(brush.Strength + 0.05f * static_cast<float>(direction), 0.0f, 1.0f);
			else brush.Radius = std::clamp(brush.Radius * (direction > 0 ? 1.15f : 1.0f / 1.15f), 0.05f, 10000.0f);
		};
		if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) change(-1);
		if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) change(+1);
	}

}
