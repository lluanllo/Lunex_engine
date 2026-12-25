#include "stpch.h"
#include "CurveTool.h"
#include "SurfacePick.h"

#include "Editor/Selection/EntitySelection.h"
#include "Math/Spline.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/RouteSystem.h"
#include "UI/Icons/Icons.h"
#include "UI/UICore.h"

#include <imgui.h>
#include <ImGuizmo.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr ImU32 kLine = IM_COL32(255, 150, 45, 255), kLineHot = IM_COL32(255, 205, 120, 255), kEdge = IM_COL32(15, 15, 18, 210);
		constexpr ImU32 kPoint = IM_COL32(255, 255, 255, 255), kPicked = IM_COL32(255, 120, 20, 255), kFirst = IM_COL32(95, 215, 110, 255);
		constexpr ImU32 kStop = IM_COL32(70, 200, 255, 255), kTangent = IM_COL32(170, 170, 185, 255);
		constexpr float kReach = 11.0f, kLineReach = 8.0f;
		constexpr const char* kMenu = "##CurveMenu";

		float Distance(const glm::vec2& p, const glm::vec2& a, const glm::vec2& b, float& along) {
			const glm::vec2 ab = b - a;
			const float l = glm::dot(ab, ab);
			along = l > 1e-6f ? std::clamp(glm::dot(p - a, ab) / l, 0.0f, 1.0f) : 0.0f;
			return glm::length(p - (a + ab * along));
		}

		void Dot(ImDrawList* dl, const glm::vec2& p, float radius, ImU32 color) {
			dl->AddCircleFilled(ToImVec2(p), radius + 2.0f, kEdge, 24);
			dl->AddCircleFilled(ToImVec2(p), radius, color, 24);
		}

		void Diamond(ImDrawList* dl, const glm::vec2& p, float radius, ImU32 color) {
			auto shape = [&](float r, ImU32 c) { dl->AddQuadFilled(ImVec2(p.x, p.y - r), ImVec2(p.x + r, p.y), ImVec2(p.x, p.y + r), ImVec2(p.x - r, p.y), c); };
			shape(radius + 2.5f, kEdge);
			shape(radius, color);
		}

		void Label(ImDrawList* dl, const glm::vec2& p, const char* text) {
			const ImVec2 size = ImGui::CalcTextSize(text), at(p.x + 12.0f, p.y - size.y - 6.0f);
			dl->AddRectFilled(ImVec2(at.x - 5.0f, at.y - 2.0f), ImVec2(at.x + size.x + 5.0f, at.y + size.y + 2.0f), IM_COL32(20, 20, 24, 225), 4.0f);
			dl->AddText(at, IM_COL32(235, 235, 240, 255), text);
		}
	}

	void CurveTool::Cancel() {
		m_Drag = Part::None;
		m_Index = m_Point = -1;
		m_Drawing = m_Over = m_GizmoUsed = false;
		m_Curve = m_Route = {};
	}

	bool CurveTool::OnDelete() {
		if (!m_Curve || !m_Curve.HasComponent<CurveComponent>()) return false;
		auto& points = m_Curve.GetComponent<CurveComponent>().Points;
		if (m_Point < 0 || m_Point >= static_cast<int>(points.size())) return false;
		points.erase(points.begin() + m_Point);
		m_Point = points.empty() ? -1 : std::min(m_Point, static_cast<int>(points.size()) - 1);
		m_Drag = Part::None;
		return true;
	}

	bool CurveTool::OnFinish() {
		const bool used = m_Drawing || m_Point >= 0;
		m_Drawing = false;
		m_Point = -1;
		return used;
	}

	int CurveTool::InsertAt(const Math::Spline& curve, float at) {
		auto& c = m_Curve.GetComponent<CurveComponent>();
		// After the last point that the curve passes before `at`
		int after = -1;
		const float distance = at * curve.Length();
		for (int i = 0; i < static_cast<int>(c.Points.size()); i++) {
			const float d = i == 0 ? 0.0f : curve.Closest(ToWorld(c.Points[static_cast<size_t>(i)].Position));
			if (d <= distance + 1e-4f) after = i;
			else break;
		}
		Math::SplinePoint p;
		p.Position = ToLocal(curve.PositionAt(distance));
		const glm::vec3 tangent = glm::mat3(glm::inverse(m_World)) * curve.TangentAt(distance) * std::max(curve.Length() / static_cast<float>(std::max<size_t>(c.Points.size(), 1)) / 6.0f, 0.1f);
		p.TangentIn = -tangent;
		p.TangentOut = tangent;
		c.Points.insert(c.Points.begin() + after + 1, p);
		return after + 1;
	}

	void CurveTool::Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, const SnapSettings& snap, bool input) {
		Entity active = selection.GetActive();
		Entity route = active && active.HasComponent<RouteComponent>() ? active : Entity{};
		Entity owner = route ? RouteSystem::CurveEntity(scene, route) : active && active.HasComponent<CurveComponent>() ? active : Entity{};
		if (!owner) { Cancel(); return; }
		if (owner != m_Curve || route != m_Route) {
			Cancel();
			m_Curve = owner;
			m_Route = route;
			m_Drawing = s_DrawNext;
		}
		s_DrawNext = false;
		m_World = scene.GetWorldTransform(owner);
		auto& c = owner.GetComponent<CurveComponent>();
		if (m_Point >= static_cast<int>(c.Points.size())) m_Point = -1;

		const Math::Spline curve = RouteSystem::CurveOf(scene, owner);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ViewportRect& rect = projection.GetRect();
		dl->PushClipRect(ToImVec2(rect.Min), ToImVec2(rect.Max), true);
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
		const bool onBar = mouse.x >= m_BarMin.x && mouse.y >= m_BarMin.y && mouse.x < m_BarMax.x && mouse.y < m_BarMax.y;
		const bool gizmoOver = m_Point >= 0 && (m_GizmoUsed || ImGuizmo::IsOver());
		const bool free = input && !onBar && !gizmoOver && m_Drag == Part::None && !ImGui::IsPopupOpen(kMenu);

		// ---- What is under the mouse: points first, then stops, handles and the line ----
		Spot hot;
		float best = kReach;
		auto consider = [&](Part what, int index, const glm::vec3& world, float bonus = 0.0f) {
			const auto p = projection.WorldToScreen(world);
			if (!p) return;
			const float d = glm::length(*p - mouse) - bonus;
			if (d < best) { best = d; hot = { what, index, 0.0f }; }
		};
		const bool bezier = c.Kind == Math::SplineKind::Bezier;
		if (free) {
			if (bezier)
				for (int i = 0; i < static_cast<int>(c.Points.size()); i++) {
					consider(Part::TangentIn, i, ToWorld(c.Points[i].Position + c.Points[i].TangentIn));
					consider(Part::TangentOut, i, ToWorld(c.Points[i].Position + c.Points[i].TangentOut));
				}
			if (m_Route)
				for (int i = 0; i < static_cast<int>(m_Route.GetComponent<RouteComponent>().Stops.size()); i++)
					consider(Part::Stop, i, curve.PositionAt(std::clamp(m_Route.GetComponent<RouteComponent>().Stops[i].At, 0.0f, 1.0f) * curve.Length()), 1.0f);
			for (int i = 0; i < static_cast<int>(c.Points.size()); i++) consider(Part::Point, i, ToWorld(c.Points[i].Position), 2.0f);
		}

		// ---- The line, with arrows that say which way ----
		const int steps = std::clamp(static_cast<int>(curve.Length() * 3.0f), 16, 1024);
		std::vector<std::optional<glm::vec2>> line(static_cast<size_t>(steps) + 1);
		for (int i = 0; i <= steps; i++) line[i] = projection.WorldToScreen(curve.PositionAt(curve.Length() * i / steps));
		float nearest = m_Drag == Part::Stop ? 1e9f : kLineReach, nearestAt = -1.0f;
		glm::vec2 nearestPoint(0.0f);
		for (int i = 0; i < steps; i++) {
			if (!line[i] || !line[i + 1]) continue;
			float along = 0.0f;
			const float d = Distance(mouse, *line[i], *line[i + 1], along);
			if (d < nearest) { nearest = d; nearestAt = (i + along) / steps; nearestPoint = glm::mix(*line[i], *line[i + 1], along); }
		}
		const bool lineHot = free && hot.What == Part::None && nearestAt >= 0.0f && c.Points.size() > 1;
		if (lineHot) hot = { Part::Line, -1, nearestAt };
		for (int pass = 0; pass < 2; pass++)
			for (int i = 0; i < steps; i++)
				if (line[i] && line[i + 1]) dl->AddLine(ToImVec2(*line[i]), ToImVec2(*line[i + 1]), pass ? (lineHot ? kLineHot : kLine) : kEdge, pass ? 3.0f : 6.0f);
		float walked = 0.0f;
		for (int i = 0; i < steps; i++) {
			if (!line[i] || !line[i + 1]) continue;
			const glm::vec2 way = *line[i + 1] - *line[i];
			const float l = glm::length(way);
			if ((walked += l) < 90.0f || l < 0.5f) continue;
			walked = 0.0f;
			const glm::vec2 f = way / l, s(-f.y, f.x), tip = *line[i + 1] + f * 7.0f;
			dl->AddTriangleFilled(ToImVec2(tip), ToImVec2(tip - f * 14.0f + s * 7.0f), ToImVec2(tip - f * 14.0f - s * 7.0f), lineHot ? kLineHot : kLine);
		}

		// ---- Handles ----
		for (int i = 0; i < static_cast<int>(c.Points.size()); i++) {
			const auto p = projection.WorldToScreen(ToWorld(c.Points[i].Position));
			if (!p) continue;
			if (bezier)
				for (int side = 0; side < 2; side++) {
					const auto h = projection.WorldToScreen(ToWorld(c.Points[i].Position + (side ? c.Points[i].TangentOut : c.Points[i].TangentIn)));
					if (!h) continue;
					const Part part = side ? Part::TangentOut : Part::TangentIn;
					dl->AddLine(ToImVec2(*p), ToImVec2(*h), kTangent, 1.5f);
					Dot(dl, *h, (hot.What == part && hot.Index == i) || (m_Drag == part && m_Index == i) ? 6.0f : 4.0f, kTangent);
				}
			const bool over = (hot.What == Part::Point && hot.Index == i) || (m_Drag == Part::Point && m_Index == i);
			Dot(dl, *p, over ? 9.0f : 7.0f, i == m_Point ? kPicked : i == 0 ? kFirst : kPoint);
			if (over && m_Drag == Part::None) Label(dl, *p, ("Point " + std::to_string(i) + (i == 0 ? " (start)" : "")).c_str());
		}
		if (m_Route) {
			const auto& stops = m_Route.GetComponent<RouteComponent>().Stops;
			for (int i = 0; i < static_cast<int>(stops.size()); i++) {
				const auto p = projection.WorldToScreen(curve.PositionAt(std::clamp(stops[i].At, 0.0f, 1.0f) * curve.Length()));
				if (!p) continue;
				const bool over = (hot.What == Part::Stop && hot.Index == i) || (m_Drag == Part::Stop && m_Index == i);
				Diamond(dl, *p, over ? 11.0f : 8.5f, kStop);
				char text[96];
				if (over) std::snprintf(text, sizeof(text), "Stop %d: waits %.1f s%s%.40s", i, stops[i].Wait, stops[i].Event.empty() ? "" : ", ", stops[i].Event.c_str());
				else std::snprintf(text, sizeof(text), "%.1f s", stops[i].Wait);
				Label(dl, *p, text);
			}
		}
		if (lineHot && !m_Drawing) { Dot(dl, nearestPoint, 5.0f, kLineHot); Label(dl, nearestPoint, "Click: new point"); }

		// ---- Drawing: a rubber line from the last point to the floor under the mouse ----
		std::unordered_set<uint32_t> skip{ static_cast<uint32_t>(owner) };
		if (m_Route) skip.insert(static_cast<uint32_t>(m_Route));
		auto floor = [&](float height) {
			glm::vec3 at = SurfacePick::PickOrGround(scene, projection, mouse, height, skip);
			if (snap.Enabled != ImGui::GetIO().KeyCtrl && snap.Translate > 0.0f) { at.x = std::round(at.x / snap.Translate) * snap.Translate; at.z = std::round(at.z / snap.Translate) * snap.Translate; }
			return at;
		};
		const float height = c.Points.empty() ? m_World[3].y : ToWorld(c.Points.back().Position).y;
		if (m_Drawing && free && hot.What != Part::Point) {
			const glm::vec3 at = floor(height);
			if (const auto p = projection.WorldToScreen(at)) {
				if (!c.Points.empty())
					if (const auto last = projection.WorldToScreen(ToWorld(c.Points.back().Position))) dl->AddLine(ToImVec2(*last), ToImVec2(*p), kLineHot, 2.0f);
				Dot(dl, *p, 6.0f, kLineHot);
			}
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				Math::SplinePoint point;
				point.Position = ToLocal(at);
				if (!c.Points.empty()) {
					const glm::vec3 way = (point.Position - c.Points.back().Position) / 3.0f;
					point.TangentIn = -way;
					point.TangentOut = way;
				}
				c.Points.push_back(point);
			}
		}
		// Click on the first point while drawing: closed, and done
		else if (m_Drawing && hot.What == Part::Point && hot.Index == 0 && c.Points.size() > 2 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			c.Closed = true;
			m_Drawing = false;
		}
		// ---- Press ----
		else if (free && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			m_Press = mouse;
			m_Moved = false;
			if (hot.What == Part::Line) {
				m_Index = m_Point = InsertAt(curve, hot.At);
				m_Drag = Part::Point;
			}
			else if (hot.What != Part::None) {
				m_Drag = hot.What;
				m_Index = hot.Index;
				if (hot.What == Part::Point) m_Point = hot.Index;
			}
			else m_Point = -1;   // (the click goes on to pick an entity)
		}
		else if (free && hot.What != Part::None && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= 16.0f) {
			m_Menu = hot;
			if (hot.What == Part::Point) m_Menu.At = curve.Length() > 0.0f ? curve.Closest(ToWorld(c.Points[hot.Index].Position)) / curve.Length() : 0.0f;
			ImGui::OpenPopup(kMenu);
		}
		if (m_Drawing && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= 16.0f) m_Drawing = false;

		// ---- Drag ----
		if (m_Drag != Part::None) {
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Drag = Part::None;
			else if (m_Moved || glm::length(mouse - m_Press) > 3.0f) {
				m_Moved = true;
				if (m_Drag == Part::Stop) {
					auto& stops = m_Route.GetComponent<RouteComponent>().Stops;
					if (m_Index < static_cast<int>(stops.size()) && nearestAt >= 0.0f) stops[m_Index].At = nearestAt;
				}
				else if (m_Index < static_cast<int>(c.Points.size())) {
					Math::SplinePoint& point = c.Points[m_Index];
					const bool handle = m_Drag != Part::Point;
					const glm::vec3 now = ToWorld(!handle ? point.Position : point.Position + (m_Drag == Part::TangentIn ? point.TangentIn : point.TangentOut));
					glm::vec3 to = now;
					if (ImGui::GetIO().KeyShift) {   // up and down
						glm::vec3 facing = projection.ViewForward();
						facing.y = 0.0f;
						if (glm::length(facing) > 1e-3f)
							if (const auto at = projection.ScreenToPlane(mouse, now, glm::normalize(facing))) to.y = at->y;
					}
					else if (handle) {
						if (const auto at = projection.ScreenToPlane(mouse, now, glm::vec3(0.0f, 1.0f, 0.0f))) to = *at;
					}
					else to = floor(now.y);
					const glm::vec3 local = ToLocal(to);
					if (!handle) point.Position = local;
					else {
						// The other handle stays in line, with its own length (Alt: alone)
						glm::vec3 &one = m_Drag == Part::TangentIn ? point.TangentIn : point.TangentOut, &other = m_Drag == Part::TangentIn ? point.TangentOut : point.TangentIn;
						one = local - point.Position;
						if (!ImGui::GetIO().KeyAlt && glm::length(one) > 1e-4f) other = -glm::normalize(one) * glm::length(other);
					}
				}
			}
		}
		dl->PopClipRect();

		PointGizmo(projection, snap);
		DrawBar(rect, curve);
		DrawMenu(curve);
		m_Over = m_Drag != Part::None || hot.What != Part::None || (m_Drawing && input) || onBar || gizmoOver || ImGui::IsPopupOpen(kMenu);
	}

	void CurveTool::PointGizmo(const ViewportProjection& projection, const SnapSettings& snap) {
		m_GizmoUsed = false;
		if (m_Point < 0 || m_Drag != Part::None || m_Drawing || !m_Curve) return;
		auto& points = m_Curve.GetComponent<CurveComponent>().Points;
		if (m_Point >= static_cast<int>(points.size())) return;
		const ViewportRect& rect = projection.GetRect();
		ImGuizmo::SetOrthographic(projection.IsOrthographic());
		ImGuizmo::SetDrawlist();
		ImGuizmo::SetRect(rect.Min.x, rect.Min.y, rect.Size().x, rect.Size().y);
		glm::mat4 matrix = glm::translate(glm::mat4(1.0f), ToWorld(points[m_Point].Position));
		const float steps[3] = { snap.Translate, snap.Translate, snap.Translate };
		ImGuizmo::Manipulate(glm::value_ptr(projection.GetView()), glm::value_ptr(projection.GetProjection()), ImGuizmo::TRANSLATE, ImGuizmo::WORLD,
			glm::value_ptr(matrix), nullptr, snap.Enabled != ImGui::GetIO().KeyCtrl ? steps : nullptr);
		if (!ImGuizmo::IsUsing()) return;
		m_GizmoUsed = true;
		points[m_Point].Position = ToLocal(glm::vec3(matrix[3]));
	}

	void CurveTool::DrawBar(const ViewportRect& rect, const Math::Spline& curve) {
		auto& c = m_Curve.GetComponent<CurveComponent>();
		const float button = 26.0f, pad = 5.0f, width = std::min(rect.Size().x - 20.0f, 620.0f);
		if (width < 320.0f) { m_BarMin = m_BarMax = glm::vec2(0.0f); return; }
		m_BarMin = { rect.Min.x + (rect.Size().x - width) * 0.5f, rect.Max.y - button - pad * 2.0f - 14.0f };
		m_BarMax = { m_BarMin.x + width, m_BarMin.y + button + pad * 2.0f };
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(ToImVec2(m_BarMin), ToImVec2(m_BarMax), IM_COL32(30, 30, 30, 225), 6.0f);
		dl->AddRect(ToImVec2(m_BarMin), ToImVec2(m_BarMax), m_Drawing ? kPicked : IM_COL32(70, 70, 70, 160), 6.0f, 0, m_Drawing ? 1.5f : 1.0f);
		const ImVec2 back = ImGui::GetCursorScreenPos();
		ImGui::PushID("##CurveBar");
		ImGui::SetCursorScreenPos(ImVec2(m_BarMin.x + pad, m_BarMin.y + pad));

		UI::IconButtonProps props;
		props.Size = button;
		props.Selected = m_Drawing;
		props.Tooltip = "Draw: each click on the floor adds a point (Enter or right click to finish)";
		if (UI::IconButton("draw", UI::Icon::Pencil, props)) { m_Drawing = !m_Drawing; m_Point = -1; }
		ImGui::SameLine(0.0f, 4.0f);
		props.Selected = c.Closed;
		props.Tooltip = "Closed: the last point joins the first";
		if (UI::IconButton("closed", UI::Icon::Refresh, props)) c.Closed = !c.Closed;
		ImGui::SameLine(0.0f, 4.0f);
		ImGui::SetNextItemWidth(104.0f);
		int kind = static_cast<int>(c.Kind);
		if (ImGui::Combo("##kind", &kind, "Smooth\0Bezier\0Straight\0")) {
			c.Kind = static_cast<Math::SplineKind>(kind);
			// Handles that were never set: along the curve, not all on the point
			if (c.Kind == Math::SplineKind::Bezier)
				for (size_t i = 0; i < c.Points.size(); i++) {
					Math::SplinePoint& p = c.Points[i];
					if (p.TangentIn != glm::vec3(0.0f) || p.TangentOut != glm::vec3(0.0f)) continue;
					const size_t n = c.Points.size();
					const glm::vec3 before = c.Points[i ? i - 1 : c.Closed ? n - 1 : 0].Position, after = c.Points[i + 1 < n ? i + 1 : c.Closed ? 0 : n - 1].Position;
					p.TangentOut = (after - before) / 6.0f;
					p.TangentIn = -p.TangentOut;
				}
		}
		if (m_Route) {
			ImGui::SameLine(0.0f, 4.0f);
			props.Selected = false;
			props.Tooltip = "Add a stop: drag it along the curve";
			props.Color = kStop;
			if (UI::IconButton("stop", UI::Icon::Plus, props)) {
				Route::Stop stop;
				stop.At = 0.5f;
				m_Route.GetComponent<RouteComponent>().Stops.push_back(stop);
			}
		}
		ImGui::SameLine(0.0f, 10.0f);
		ImGui::AlignTextToFramePadding();
		const std::string text = m_Drawing ? std::string("Click on the floor to add points. Enter to finish")
			: m_Point >= 0 ? "Point " + std::to_string(m_Point) + ": drag it, Shift up and down, Del removes it"
			: std::to_string(c.Points.size()) + " points, " + std::to_string(static_cast<int>(curve.Length() + 0.5f)) + " m. Drag the points, click the line to add one";
		ImGui::TextUnformatted(text.c_str());
		ImGui::PopID();
		ImGui::SetCursorScreenPos(back);
	}

	void CurveTool::DrawMenu(const Math::Spline& curve) {
		if (!ImGui::BeginPopup(kMenu)) return;
		auto& c = m_Curve.GetComponent<CurveComponent>();
		if (m_Menu.What == Part::Stop) {
			auto& stops = m_Route.GetComponent<RouteComponent>().Stops;
			if (m_Menu.Index < static_cast<int>(stops.size())) {
				ImGui::TextDisabled("Stop %d", m_Menu.Index);
				ImGui::SetNextItemWidth(110.0f);
				ImGui::DragFloat("Wait (s)", &stops[m_Menu.Index].Wait, 0.1f, 0.0f, 3600.0f, "%.1f");
				if (ImGui::MenuItem("Remove Stop")) stops.erase(stops.begin() + m_Menu.Index);
			}
		}
		else {
			if (m_Menu.What == Part::Point && m_Menu.Index < static_cast<int>(c.Points.size())) {
				ImGui::TextDisabled("Point %d", m_Menu.Index);
				if (ImGui::MenuItem("Remove Point", "Del")) { m_Point = m_Menu.Index; OnDelete(); }
				if (c.Closed && m_Menu.Index > 0 && ImGui::MenuItem("Start Here")) std::rotate(c.Points.begin(), c.Points.begin() + m_Menu.Index, c.Points.end());
			}
			else if (ImGui::MenuItem("Add Point Here")) m_Point = InsertAt(curve, m_Menu.At);
			if (m_Route && ImGui::MenuItem("Add Stop Here")) {
				Route::Stop stop;
				stop.At = m_Menu.At;
				m_Route.GetComponent<RouteComponent>().Stops.push_back(stop);
			}
			if (ImGui::MenuItem("Reverse")) {
				std::reverse(c.Points.begin(), c.Points.end());
				for (auto& p : c.Points) std::swap(p.TangentIn, p.TangentOut);
			}
			ImGui::MenuItem("Closed", nullptr, &c.Closed);
		}
		ImGui::EndPopup();
	}

}
