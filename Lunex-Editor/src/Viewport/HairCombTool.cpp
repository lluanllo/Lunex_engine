#include "stpch.h"
#include "HairCombTool.h"

#include "Editor/HairComb/HairCombSession.h"
#include "UI/UICore.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Lunex {

	namespace {
		constexpr float kLeastRadius = 10.0f, kMostRadius = 300.0f;
		constexpr float kLeastStrength = 0.05f, kMostStrength = 1.0f;
		constexpr float kDabInterval = 1.0f / 30.0f;
		constexpr int kMostHeldDabs = 4;
		constexpr int kMostCombDabs = 16;

		// What the camera sees of the guides, which are in the space of the mesh
		class GuideView {
		public:
			GuideView(const ViewportProjection& projection, const glm::mat4& world)
				: m_Projection(projection), m_World(world), m_Local(glm::inverse(glm::mat3(world))),
				m_Normals(glm::transpose(glm::inverse(glm::mat3(world)))), m_Camera(glm::inverse(projection.GetView())[3]) {}

			bool Faces(const glm::vec3& root, const glm::vec3& normal) const {
				const glm::vec3 toCamera = m_Projection.IsOrthographic() ? -m_Projection.ViewForward() : m_Camera - ToWorld(root);
				return glm::dot(m_Normals * normal, toCamera) > 0.0f;
			}

			std::optional<glm::vec2> Screen(const glm::vec3& point) const { return m_Projection.WorldToScreen(ToWorld(point)); }

			// 1 at the center of the brush, smoothly to 0 at its edge
			float Reach(const glm::vec3& point, const glm::vec2& center, float radius) const {
				const auto at = Screen(point);
				if (!at) return 0.0f;
				const float t = std::min(glm::length(*at - center) / radius, 1.0f);
				return 1.0f - t * t * (3.0f - 2.0f * t);
			}

			// A movement of the mouse as one of a point, parallel to the view
			glm::vec3 Moved(const glm::vec3& point, const glm::vec2& pixels) const {
				const glm::vec3 from = ToWorld(point);
				const auto at = m_Projection.WorldToScreen(from);
				if (!at) return glm::vec3(0.0f);
				const auto to = m_Projection.ScreenToPlane(*at + pixels, from, m_Projection.ViewForward());
				return to ? m_Local * (*to - from) : glm::vec3(0.0f);
			}

		private:
			glm::vec3 ToWorld(const glm::vec3& point) const { return glm::vec3(m_World * glm::vec4(point, 1.0f)); }

			const ViewportProjection& m_Projection;
			glm::mat4 m_World;
			glm::mat3 m_Local, m_Normals;
			glm::vec3 m_Camera;
		};

		// The tool in use with the keys held
		Nature::Comb HeldTool(Nature::Comb tool) {
			using Nature::Comb;
			const ImGuiIO& io = ImGui::GetIO();
			if (io.KeyShift) return Comb::Smooth;
			if (!io.KeyCtrl) return tool;
			switch (tool) {
				case Comb::Lengthen: return Comb::Shorten;
				case Comb::Shorten: return Comb::Lengthen;
				case Comb::Puff: return Comb::Flatten;
				case Comb::Flatten: return Comb::Puff;
				case Comb::Gel: return Comb::Wash;
				case Comb::Wash: return Comb::Gel;
				default: return tool;
			}
		}

		bool DabAt(HairCombSession& session, const GuideView& view, Nature::Comb tool, const glm::vec2& center, const glm::vec2& motion) {
			const HairCombBrush brush = session.Brush();
			bool touched = false;
			for (int side = 0; side < (brush.MirrorX ? 2 : 1); side++) {
				const auto flip = [side](const glm::vec3& v) { return side ? glm::vec3(-v.x, v.y, v.z) : v; };
				Nature::HairStroke stroke;
				stroke.Tool = tool;
				stroke.Strength = brush.Strength;
				stroke.Reaches = [&](const glm::vec3& point) { return view.Reach(flip(point), center, brush.Radius); };
				stroke.Moves = [&](const glm::vec3& point) { return flip(view.Moved(flip(point), motion)); };
				touched |= session.Dab(std::move(stroke), [&](const Nature::HairGuide& guide) {
					return !brush.FrontOnly || view.Faces(flip(guide.Root), flip(guide.Normal));
				});
			}
			return touched;
		}

		void DrawGuides(HairCombSession& session, const ViewportProjection& projection, const glm::vec2* brushAt) {
			const HairCombBrush& brush = session.Brush();
			const GuideView view(projection, session.World());
			ImVec4 accent = UI::Colors::Primary().ToImVec4();
			accent.w = 0.55f;
			const ImU32 plain = ImGui::GetColorU32(accent);
			accent = ImVec4(accent.x + (1.0f - accent.x) * 0.5f, accent.y + (1.0f - accent.y) * 0.5f, accent.z + (1.0f - accent.z) * 0.5f, 1.0f);
			const ImU32 reached = ImGui::GetColorU32(accent);

			ImDrawList* draw = ImGui::GetWindowDrawList();
			const Nature::HairGroom& groom = session.Groom();
			for (size_t g = 0; g < groom.Guides.size(); g++) {
				const Nature::HairGuide& guide = groom.Guides[g];
				if (brush.FrontOnly && !view.Faces(guide.Root, guide.Normal)) continue;
				const auto points = Nature::PointsOf(guide, session.Lengths()[g]);
				std::array<ImVec2, Nature::kGuideSteps + 1> line;
				int count = 0;
				bool under = false;
				for (const glm::vec3& point : points) {
					const auto at = view.Screen(point);
					if (!at) break;
					line[static_cast<size_t>(count++)] = ToImVec2(*at);
					under = under || (brushAt && glm::length(*at - *brushAt) < brush.Radius);
				}
				if (!count) continue;
				const ImU32 color = under ? reached : plain;
				draw->AddPolyline(line.data(), count, color, 0, 1.0f);
				draw->AddCircleFilled(line[0], 1.8f, color, 6);
			}
		}

		void DrawCursor(const HairCombBrush& brush, const glm::vec2& at) {
			ImDrawList* draw = ImGui::GetWindowDrawList();
			const ImU32 color = IM_COL32(235, 235, 235, 230);
			draw->AddCircle(ToImVec2(at), brush.Radius, color, 48, 1.6f);
			draw->AddCircle(ToImVec2(at), brush.Radius * brush.Strength, (color & 0x00FFFFFF) | 0x70000000, 48, 1.0f);
			draw->AddCircleFilled(ToImVec2(at), 2.0f, color);
		}
	}

	void HairCombTool::Cancel(HairCombSession& session) {
		if (m_Stroking) session.EndStroke();
		m_Stroking = false;
		m_Sizing = false;
	}

	void HairCombTool::Update(HairCombSession& session, const ViewportProjection& projection, bool canStart) {
		if (!session.IsActive()) return;
		const ImGuiIO& io = ImGui::GetIO();
		const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
		if ((canStart || m_Stroking) && !io.WantTextInput) HandleKeys(session);

		if (m_Stroking && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			session.EndStroke();
			m_Stroking = false;
		}
		const bool sizing = !m_Stroking && Size(session, mouse, canStart && projection.GetRect().Contains(mouse));

		if (!m_Stroking && !sizing && canStart && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && projection.GetRect().Contains(mouse)) {
			session.BeginStroke();
			m_Stroking = true;
			m_Last = mouse;
			m_Time = kDabInterval;   // the first dab is at once
		}
		if (m_Stroking) Stroke(session, projection, mouse);

		const glm::vec2 at = sizing ? m_SizeAt : mouse;
		const bool cursor = sizing || ((canStart || m_Stroking) && projection.GetRect().Contains(mouse));
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->PushClipRect(ToImVec2(projection.GetRect().Min), ToImVec2(projection.GetRect().Max), true);
		if (session.Brush().Guides) DrawGuides(session, projection, cursor ? &at : nullptr);
		if (cursor) DrawCursor(session.Brush(), at);
		if (sizing) {
			char text[64];
			std::snprintf(text, sizeof(text), "%.0f px   %.0f %%", session.Brush().Radius, session.Brush().Strength * 100.0f);
			draw->AddText(ImVec2(mouse.x + 16.0f, mouse.y - 8.0f), IM_COL32(240, 240, 240, 255), text);
		}
		draw->PopClipRect();
	}

	void HairCombTool::Stroke(HairCombSession& session, const ViewportProjection& projection, const glm::vec2& mouse) {
		const GuideView view(projection, session.World());
		const Nature::Comb tool = HeldTool(session.Brush().Tool);
		bool touched = false;
		if (tool == Nature::Comb::Comb) {
			// Long moves in parts, so the brush misses nothing on the way
			const glm::vec2 moved = mouse - m_Last;
			const float distance = glm::length(moved);
			if (distance > 0.0f) {
				const float step = std::max(session.Brush().Radius * 0.25f, 4.0f);
				const int dabs = std::clamp(static_cast<int>(std::ceil(distance / step)), 1, kMostCombDabs);
				const glm::vec2 part = moved / static_cast<float>(dabs);
				for (int i = 0; i < dabs; i++) touched |= DabAt(session, view, tool, m_Last + part * static_cast<float>(i), part);
			}
		}
		else {
			m_Time = std::min(m_Time + ImGui::GetIO().DeltaTime, kDabInterval * kMostHeldDabs);
			for (; m_Time >= kDabInterval; m_Time -= kDabInterval) touched |= DabAt(session, view, tool, mouse, glm::vec2(0.0f));
		}
		m_Last = mouse;
		if (touched) session.Publish();
	}

	// F and the mouse: sideways the radius, up and down the strength
	bool HairCombTool::Size(HairCombSession& session, const glm::vec2& mouse, bool canStart) {
		const ImGuiIO& io = ImGui::GetIO();
		const bool held = ImGui::IsKeyDown(ImGuiKey_F) && !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !ImGui::IsMouseDown(ImGuiMouseButton_Right);
		if (!m_Sizing) {
			if (!held || !canStart) return false;
			m_Sizing = true;
			m_SizeMouse = m_SizeAt = mouse;
		}
		else if (!held) { m_Sizing = false; return false; }
		HairCombBrush& brush = session.Brush();
		const glm::vec2 moved = mouse - m_SizeMouse;
		brush.Radius = std::clamp(brush.Radius + moved.x, kLeastRadius, kMostRadius);
		brush.Strength = std::clamp(brush.Strength - moved.y * 0.004f, kLeastStrength, kMostStrength);
		m_SizeMouse = mouse;
		return true;
	}

	void HairCombTool::HandleKeys(HairCombSession& session) {
		HairCombBrush& brush = session.Brush();
		const ImGuiIO& io = ImGui::GetIO();
		auto change = [&](int direction) {
			if (io.KeyShift) brush.Strength = std::clamp(brush.Strength + 0.05f * static_cast<float>(direction), kLeastStrength, kMostStrength);
			else brush.Radius = std::clamp(brush.Radius * (direction > 0 ? 1.15f : 1.0f / 1.15f), kLeastRadius, kMostRadius);
		};
		if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) change(-1);
		if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) change(+1);
		if (!io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_C, false)) brush.Tool = Nature::Comb::Comb;
	}

}
