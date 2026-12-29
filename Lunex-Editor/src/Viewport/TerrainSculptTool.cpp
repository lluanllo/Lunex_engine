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
		using Terrain::StrokeKind;

		constexpr int kCursorSegments = 64;
		constexpr double kAirbrushInterval = 1.0 / 20.0;   // seconds between dabs while the mouse holds still
	}

	void TerrainSculptTool::Finish(Scene* scene, SculptSession& session) {
		if (m_Stroke.IsActive() && scene)
			if (Entity on = scene->GetEntityByUUID(m_On); on && on.HasComponent<TerrainComponent>()) {
				auto& component = on.GetComponent<TerrainComponent>();
				m_Stroke.End({ component.Heights, component.Mask, component.Layers, session.StoredShape(on) });
			}
		m_Stroke = {};
		m_Sizing = false;
	}

	void TerrainSculptTool::Update(Scene& scene, Entity terrain, SculptSession& session, const ViewportProjection& projection, bool canStart) {
		if (m_Stroke.IsActive() && terrain.GetUUID() != m_On) Finish(&scene, session);
		m_On = terrain.GetUUID();
		auto& component = terrain.GetComponent<TerrainComponent>();
		Terrain::Heightfield& heights = component.Heights;
		const Terrain::SculptTarget target{ heights, component.Mask, component.Layers, session.StoredShape(terrain) };
		Frame frame;
		frame.World = scene.GetWorldTransform(terrain);
		frame.ToLocal = glm::inverse(frame.World);

		const ImGuiIO& io = ImGui::GetIO();
		const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
		const double now = ImGui::GetTime();
		const std::optional<glm::vec3> hit = Pick(heights, frame, projection, mouse);
		if ((canStart || m_Stroke.IsActive()) && !io.WantTextInput) HandleKeys(session);
		if (m_Stroke.IsActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) m_Stroke.Cancel(target);

		// Sizing the brush: it stays where it was
		if (!m_Stroke.IsActive()) {
			const glm::vec2 at = m_Sizing ? m_SizeAt : hit ? glm::vec2(hit->x, hit->z) : glm::vec2(0.0f);
			if (Size(session, mouse, PixelsPerUnit(frame, projection, glm::vec3(at.x, heights.HeightAt(at), at.y)), canStart && hit.has_value())) {
				DrawCursor(heights, frame, projection, m_SizeAt, session.GetBrush(), false, 1.0f);
				const Terrain::BrushSettings& b = session.GetBrush();
				char text[64];
				std::snprintf(text, sizeof(text), "%.2f m   %.0f %%", b.Radius, b.Strength * 100.0f);
				ImGui::GetWindowDrawList()->AddText(ImVec2(mouse.x + 16.0f, mouse.y - 8.0f), IM_COL32(240, 240, 240, 255), text);
				m_LastMouse = mouse;
				return;
			}
			if (hit) m_SizeAt = glm::vec2(hit->x, hit->z);
		}

		// Ctrl smooths with the radius of the brush in use
		const BrushType type = io.KeyCtrl && !m_Stroke.IsActive() ? BrushType::Smooth : session.GetBrushType();
		Terrain::BrushSettings settings = m_Stroke.IsActive() ? m_Stroke.Settings() : session.Settings(type);
		if (!m_Stroke.IsActive() && type != session.GetBrushType()) settings.Radius = session.GetBrush().Radius;
		const Terrain::BrushInfo& info = Terrain::Brushes::Info(settings.Type);
		const bool invert = info.Invertible && io.KeyShift;

		if (m_Stroke.IsActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Stroke.End(target);
		if (!m_Stroke.IsActive()) {
			if (canStart && hit && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
				m_Pulled = glm::vec2(hit->x, hit->z);
				m_LastDabTime = now;
				if (!m_Stroke.Begin(target, settings, session.Symmetry, m_Pulled, invert)) {
					m_Said = m_Stroke.Problem() ? m_Stroke.Problem() : "";
					m_SaidUntil = now + 2.0;
				}
			}
		}
		else if (info.Stroke == StrokeKind::Lift) {
			// The ground where the stroke started follows the mouse up and down
			const glm::vec2 from = m_Stroke.From();
			const float perUnit = PixelsPerUnit(frame, projection, glm::vec3(from.x, heights.HeightAt(from), from.y));
			if (perUnit > 1e-3f) m_Stroke.Lift(target, (m_LastMouse.y - mouse.y) / perUnit);
		}
		else if (hit) {
			glm::vec2 at(hit->x, hit->z);
			if (info.Stroke == StrokeKind::Path && session.Steady) {
				// On a string: it only follows once the string is tight
				const float string = settings.Radius * session.SteadyLength, away = glm::length(at - m_Pulled);
				if (away > string) m_Pulled += (at - m_Pulled) * ((away - string) / away);
				at = m_Pulled;
			}
			const glm::vec2 before = m_Stroke.Last();
			if (info.Stroke == StrokeKind::Path || mouse != m_LastMouse) m_Stroke.To(target, at);
			if (m_Stroke.Last() != before) m_LastDabTime = now;
			else if (now - m_LastDabTime >= kAirbrushInterval) { m_Stroke.Hold(target); m_LastDabTime = now; }
		}
		m_LastMouse = mouse;

		// ---- The brush on the ground, and its copies ----
		if (m_Stroke.IsActive() && info.Stroke == StrokeKind::Line) {
			DrawLine(heights, frame, projection, m_Stroke.From(), m_Stroke.Last());
			DrawCursor(heights, frame, projection, m_Stroke.From(), settings, false, 0.6f);
			DrawCursor(heights, frame, projection, m_Stroke.Last(), settings, false, 1.0f);
		}
		else if (m_Stroke.IsActive() && info.Stroke == StrokeKind::Stamp) {
			settings.Radius = std::max(glm::length(m_Stroke.Last() - m_Stroke.From()), 1e-3f);
			DrawCursor(heights, frame, projection, m_Stroke.From(), settings, invert, 1.0f);
			DrawLine(heights, frame, projection, m_Stroke.From(), m_Stroke.Last());
		}
		else if (m_Stroke.IsActive() && info.Stroke == StrokeKind::Lift) DrawCursor(heights, frame, projection, m_Stroke.From(), settings, false, 1.0f);
		else if (hit && (canStart || m_Stroke.IsActive())) {
			const glm::vec2 mouseAt(hit->x, hit->z);
			const bool pulled = m_Stroke.IsActive() && session.Steady && info.Stroke == StrokeKind::Path;
			const glm::vec2 at = pulled ? m_Pulled : mouseAt;
			if (pulled) DrawLine(heights, frame, projection, m_Pulled, mouseAt);
			for (int i = session.Symmetry.Count() - 1; i >= 0; i--) DrawCursor(heights, frame, projection, session.Symmetry.Copy(at, i), settings, invert, i ? 0.4f : 1.0f);
		}
		if (now < m_SaidUntil && !m_Said.empty())
			ImGui::GetWindowDrawList()->AddText(ImVec2(mouse.x + 16.0f, mouse.y - 8.0f), IM_COL32(255, 190, 110, 255), m_Said.c_str());
	}

	bool TerrainSculptTool::Size(SculptSession& session, const glm::vec2& mouse, float pixelsPerUnit, bool canStart) {
		const ImGuiIO& io = ImGui::GetIO();
		const bool held = ImGui::IsKeyDown(ImGuiKey_F) && !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !ImGui::IsMouseDown(ImGuiMouseButton_Right);
		if (!m_Sizing) {
			if (!held || !canStart) return false;
			m_Sizing = true;
			m_LastMouse = mouse;
		}
		else if (!held) { m_Sizing = false; return false; }
		Terrain::BrushSettings& brush = session.GetBrush();
		const glm::vec2 moved = mouse - m_LastMouse;
		// (as many units as the mouse goes over the ground)
		if (pixelsPerUnit > 1e-3f) brush.Radius = std::clamp(brush.Radius + moved.x / pixelsPerUnit, 0.05f, 10000.0f);
		brush.Strength = std::clamp(brush.Strength - moved.y * 0.004f, 0.0f, 1.0f);
		return true;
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
		const glm::vec2& center, const Terrain::BrushSettings& settings, bool invert, float opacity) const {
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const auto color = [&](float alpha) {
			const int a = static_cast<int>(alpha * opacity);
			if (settings.Type == BrushType::Mask) return invert ? IM_COL32(150, 220, 255, a) : IM_COL32(255, 90, 90, a);
			return invert ? IM_COL32(255, 150, 90, a) : IM_COL32(240, 240, 240, a);
		};
		const auto place = [&](const glm::vec2& xz, float up) { return projection.WorldToScreen(glm::vec3(frame.World * glm::vec4(xz.x, heights.HeightAt(xz) + up, xz.y, 1.0f))); };
		// The outline follows the ground; the inner ring is where the effect begins to fade
		const auto ring = [&](float r, ImU32 c, float thickness) {
			ImVec2 points[kCursorSegments];
			for (int i = 0; i < kCursorSegments; i++) {
				const float a = 6.2831853f * static_cast<float>(i) / kCursorSegments;
				const auto screen = place(center + glm::vec2(std::cos(a), std::sin(a)) * r, 0.0f);
				if (!screen) return;
				points[i] = ImVec2(screen->x, screen->y);
			}
			draw->AddPolyline(points, kCursorSegments, c, ImDrawFlags_Closed, thickness);
		};
		ring(settings.Radius, IM_COL32(0, 0, 0, static_cast<int>(110 * opacity)), 3.2f);
		ring(settings.Radius, color(235.0f), 1.6f);
		if (settings.Hardness > 0.03f) ring(settings.Radius * settings.Hardness, color(110.0f), 1.0f);
		// How strong it is: a needle standing in the middle
		const auto foot = place(center, 0.0f), tip = place(center, settings.Radius * 0.6f * settings.Strength * (invert ? -1.0f : 1.0f));
		if (foot && tip) draw->AddLine(ImVec2(foot->x, foot->y), ImVec2(tip->x, tip->y), color(170.0f), 1.5f);
		if (foot) draw->AddCircleFilled(ImVec2(foot->x, foot->y), 2.5f, color(235.0f));
	}

	void TerrainSculptTool::DrawLine(const Terrain::Heightfield& heights, const Frame& frame, const ViewportProjection& projection, const glm::vec2& from, const glm::vec2& to) const {
		std::optional<glm::vec2> last;
		for (int i = 0; i <= 24; i++) {
			const glm::vec2 p = glm::mix(from, to, static_cast<float>(i) / 24.0f);
			const auto at = projection.WorldToScreen(glm::vec3(frame.World * glm::vec4(p.x, heights.HeightAt(p), p.y, 1.0f)));
			if (at && last) ImGui::GetWindowDrawList()->AddLine(ImVec2(last->x, last->y), ImVec2(at->x, at->y), IM_COL32(255, 170, 60, 220), 1.6f);
			last = at ? std::optional<glm::vec2>(glm::vec2(at->x, at->y)) : std::nullopt;
		}
	}

	void TerrainSculptTool::HandleKeys(SculptSession& session) {
		Terrain::BrushSettings& brush = session.GetBrush();
		const ImGuiIO& io = ImGui::GetIO();
		auto change = [&](int direction) {
			if (io.KeyShift) brush.Strength = std::clamp(brush.Strength + 0.05f * static_cast<float>(direction), 0.0f, 1.0f);
			else brush.Radius = std::clamp(brush.Radius * (direction > 0 ? 1.15f : 1.0f / 1.15f), 0.05f, 10000.0f);
		};
		if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) change(-1);
		if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) change(+1);
		// (with the right button down the keys move the camera)
		if (m_Stroke.IsActive() || io.KeyCtrl || io.KeyAlt || ImGui::IsMouseDown(ImGuiMouseButton_Right)) return;
		if (ImGui::IsKeyPressed(ImGuiKey_M, false)) session.SwitchToMask();
		if (ImGui::IsKeyPressed(ImGuiKey_X, false)) session.Symmetry.MirrorX = !session.Symmetry.MirrorX;
	}

}
