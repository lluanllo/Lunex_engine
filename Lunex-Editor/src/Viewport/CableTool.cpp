#include "stpch.h"
#include "CableTool.h"

#include "Editor/Selection/EntitySelection.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/CableSystem.h"
#include "SurfacePick.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <optional>

namespace Lunex {

	namespace {
		constexpr ImU32 kPin = IM_COL32(255, 176, 72, 255), kHot = IM_COL32(255, 235, 190, 255), kEdge = IM_COL32(15, 15, 18, 210), kRope = IM_COL32(120, 200, 255, 255), kLine = IM_COL32(255, 176, 72, 120);
		constexpr float kNear = 12.0f;   // pixels
		constexpr float kMostSlack = 4.0f;

		void Label(ImDrawList* dl, const glm::vec2& p, const char* text) {
			const ImVec2 size = ImGui::CalcTextSize(text), at(p.x - size.x * 0.5f, p.y - size.y - 14.0f);
			dl->AddRectFilled(ImVec2(at.x - 6.0f, at.y - 3.0f), ImVec2(at.x + size.x + 6.0f, at.y + size.y + 3.0f), IM_COL32(20, 20, 24, 225), 4.0f);
			dl->AddText(at, IM_COL32(235, 235, 240, 255), text);
		}
	}

	void CableTool::Cancel() {
		m_Entity = {};
		m_Drag = Handle::None;
		m_Placing = 0;
		m_Over = false;
	}

	void CableTool::Leave(Scene& scene, const ViewportProjection& projection, const glm::vec2& pixel, bool end, bool tie) {
		auto& cable = m_Entity.GetComponent<CableComponent>();
		glm::vec3 from, to;
		const bool known = CableSystem::Ends(scene, m_Entity, from, to);
		const auto hit = SurfacePick::Pick(scene, projection.ScreenToRay(pixel), { static_cast<uint32_t>(m_Entity) });
		glm::vec3 at;
		if (hit) at = hit->Point;
		// (over nothing: at the depth where it is)
		else if (const auto p = known ? projection.ScreenToPlane(pixel, end ? to : from, projection.ViewForward()) : std::nullopt) at = *p;
		else at = SurfacePick::PickOrGround(scene, projection, pixel, 0.0f, { static_cast<uint32_t>(m_Entity) });

		// One just made begins where its first end is left
		if (!end && m_Placing > 0) scene.SetWorldTransform(m_Entity, glm::translate(glm::mat4(1.0f), at));
		Entity of = tie && hit && hit->Of ? hit->Of : m_Entity;
		const glm::vec3 local(glm::inverse(scene.GetWorldTransform(of)) * glm::vec4(at, 1.0f));
		(end ? cable.To : cable.From) = of == m_Entity ? 0 : static_cast<uint64_t>(of.GetUUID());
		(end ? cable.ToAnchor : cable.FromAnchor) = local;
	}

	void CableTool::Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool input) {
		m_Over = false;
		Entity active = selection.GetActive();
		if (!active || !active.HasComponent<CableComponent>() || scene.IsHidden(active)) { Cancel(); return; }
		if (active != m_Entity) {
			Cancel();
			m_Entity = active;
			if (s_PlaceNext) m_Placing = 2;
			s_PlaceNext = false;
		}
		auto& cable = active.GetComponent<CableComponent>();
		const ViewportRect& rect = projection.GetRect();
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
		const bool tie = !ImGui::GetIO().KeyCtrl;

		if (m_Placing > 0) {
			if (input) {
				if (m_Placing == 2) {
					// (its other end goes along, so that there is something to see)
					Leave(scene, projection, mouse, false, tie);
					cable.To = 0;
					cable.ToAnchor = { 0.0f, -0.02f, 0.0f };
				}
				else Leave(scene, projection, mouse, true, tie);
				m_Over = true;
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m_Placing--;
			}
		}

		glm::vec3 from, to;
		if (!CableSystem::Ends(scene, active, from, to)) { m_Drag = Handle::None; return; }
		std::vector<glm::vec3> line = CableSystem::LineOf(scene, active);
		if (line.size() < 2) return;
		const auto middleOf = [](const std::vector<glm::vec3>& l) { return l[l.size() / 2]; };

		struct Pin { Handle Which; std::optional<glm::vec2> Screen; };
		const auto pins = [&] {
			std::vector<Pin> out;
			if (!cable.Loose) out.push_back({ Handle::Middle, projection.WorldToScreen(middleOf(line)) });
			out.push_back({ Handle::From, projection.WorldToScreen(from) });
			if (!cable.Loose) out.push_back({ Handle::To, projection.WorldToScreen(to) });
			return out;
		};

		Handle hot = m_Drag;
		if (hot == Handle::None && input && m_Placing == 0) {
			float nearest = kNear;
			glm::vec2 at(0.0f);
			for (const Pin& p : pins()) if (p.Screen) if (const float d = glm::distance(*p.Screen, mouse); d <= nearest) { nearest = d; hot = p.Which; at = *p.Screen; }
			if (hot != Handle::None && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { m_Drag = hot; m_Grab = at - mouse; }
		}
		if (m_Drag != Handle::None) {
			const glm::vec2 pixel = mouse + m_Grab;
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Drag = Handle::None;
			else if (m_Drag != Handle::Middle) { if (mouse != ToVec2(ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left])) Leave(scene, projection, pixel, m_Drag == Handle::To, tie); }
			else if (const auto p = projection.ScreenToPlane(pixel, middleOf(line), projection.ViewForward())) {
				// The rope with which its middle is as low as the mouse
				const float way = std::max(glm::distance(from, to), 0.01f);
				float low = 0.0f, high = kMostSlack;
				for (int i = 0; i < 24; i++) {
					const float slack = (low + high) * 0.5f;
					(CableRope::Hang(from, to, way * (1.0f + slack), 24)[12].y > p->y ? low : high) = slack;
				}
				if (cable.Length > 0.0f) cable.Length = way * (1.0f + low);
				else cable.Slack = low;
			}
			CableSystem::Ends(scene, active, from, to);
			line = CableSystem::LineOf(scene, active);
		}
		m_Over |= hot != Handle::None;

		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->PushClipRect(ToImVec2(rect.Min), ToImVec2(rect.Max), true);
		std::optional<glm::vec2> last;
		for (const glm::vec3& p : line) {
			const auto s = projection.WorldToScreen(p);
			if (s && last) dl->AddLine(ToImVec2(*last), ToImVec2(*s), kLine, 1.5f);
			last = s;
		}
		for (const Pin& p : pins()) {
			if (!p.Screen) continue;
			const bool over = p.Which == hot;
			const float radius = over ? 7.0f : 5.5f;
			dl->AddCircleFilled(ToImVec2(*p.Screen), radius + 2.0f, kEdge, 24);
			dl->AddCircleFilled(ToImVec2(*p.Screen), radius, over ? kHot : p.Which == Handle::Middle ? kRope : kPin, 24);
			if (!over) continue;
			char text[160];
			if (p.Which == Handle::Middle) std::snprintf(text, sizeof(text), "%.2f m of rope", CableSystem::LengthOf(scene, active));
			else {
				const uint64_t id = p.Which == Handle::To ? cable.To : cable.From;
				Entity of = id ? scene.GetEntityByUUID(id) : Entity{};
				if (of) std::snprintf(text, sizeof(text), "Tied to %s  (Ctrl: to nothing)", of.GetName().c_str());
				else std::snprintf(text, sizeof(text), "%s  (drop it on an object to tie it)", p.Which == Handle::To ? "End" : "Beginning");
			}
			Label(dl, *p.Screen, text);
		}
		if (m_Placing > 0 && input) Label(dl, mouse, m_Placing == 2 ? "Click where it begins" : "Click where it ends");
		dl->PopClipRect();
	}

}
