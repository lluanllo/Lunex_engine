#include "stpch.h"
#include "DecalTool.h"

#include "Editor/Selection/EntitySelection.h"
#include "Renderer/Decals/DecalList.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "SurfacePick.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr ImU32 kPin = IM_COL32(120, 214, 190, 255), kHot = IM_COL32(225, 255, 245, 255), kEdge = IM_COL32(15, 15, 18, 210), kOther = IM_COL32(120, 214, 190, 150);
		constexpr float kNear = 12.0f, kSeenFrom = 40.0f;   // pixels; metres

		glm::vec3 SizeOf(const glm::mat4& world) { return { glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])) }; }

		// How much it is turned around its normal, from the way OnSurface leaves it
		float TurnOf(const glm::mat4& world) {
			const glm::mat4 straight = DecalList::OnSurface(glm::vec3(0.0f), glm::vec3(world[1]), glm::vec3(1.0f), 0.0f);
			const glm::vec3 side = glm::normalize(glm::vec3(world[0]));
			return std::atan2(glm::dot(side, glm::vec3(straight[2])), glm::dot(side, glm::vec3(straight[0])));
		}
	}

	void DecalTool::Cancel() {
		m_Entity = {};
		m_Drag = Handle::None;
		m_Placing = m_Over = m_OverPin = false;
	}

	void DecalTool::Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool input) {
		m_Over = m_OverPin = false;
		const ViewportRect& rect = projection.GetRect();
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
		const glm::vec3 eye = projection.ScreenToRay((rect.Min + rect.Max) * 0.5f).Origin;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		Entity active = selection.GetActive();
		const bool mine = active && active.HasComponent<DecalComponent>() && !scene.IsHidden(active);

		dl->PushClipRect(ToImVec2(rect.Min), ToImVec2(rect.Max), true);
		if (!mine || active != m_Entity) {
			Cancel();
			if (mine) { m_Entity = active; m_Placing = s_PlaceNext; s_PlaceNext = false; }
		}

		if (mine) {
			glm::mat4 world = scene.GetWorldTransform(active);
			const glm::vec3 size = glm::max(SizeOf(world), glm::vec3(1e-3f));
			const auto place = [&](const glm::vec2& pixel) {
				const auto hit = SurfacePick::Pick(scene, projection.ScreenToRay(pixel));
				if (!hit) return;
				// (towards who looks: the back of a wall seen from inside too)
				const glm::vec3 normal = glm::dot(hit->Normal, hit->Point - eye) > 0.0f ? -hit->Normal : hit->Normal;
				world = DecalList::OnSurface(hit->Point, normal, size, TurnOf(world));
				scene.SetWorldTransform(active, world);
			};

			if (m_Placing) {
				if (input) { place(mouse); m_Over = true; }
				if (input && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m_Placing = false;
			}
			const auto middle = projection.WorldToScreen(glm::vec3(world[3]));
			const glm::vec3 cornerAt(world * glm::vec4(0.5f, 0.0f, -0.5f, 1.0f));
			auto corner = projection.WorldToScreen(cornerAt);

			Handle hot = m_Drag;
			if (hot == Handle::None && input && !m_Placing) {
				if (middle && glm::distance(*middle, mouse) <= kNear) hot = Handle::Middle;
				if (corner && glm::distance(*corner, mouse) <= kNear && (hot == Handle::None || glm::distance(*corner, mouse) < glm::distance(*middle, mouse))) hot = Handle::Corner;
				if (hot != Handle::None && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { m_Drag = hot; m_Grab = *(hot == Handle::Middle ? middle : corner) - mouse; }
			}
			if (m_Drag != Handle::None && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Drag = Handle::None;
			else if (m_Drag == Handle::Middle) place(mouse + m_Grab);
			else if (m_Drag == Handle::Corner) {
				const glm::vec3 at(world[3]), up = glm::normalize(glm::vec3(world[1]));
				if (const auto p = projection.ScreenToPlane(mouse + m_Grab, at, up)) {
					const glm::vec3 from = cornerAt - at, to = *p - at;
					const float grow = glm::length(to) / std::max(glm::length(from), 1e-4f);
					float turn = TurnOf(world) + std::atan2(glm::dot(up, glm::cross(to, from)), glm::dot(from, to));
					if (ImGui::GetIO().KeyCtrl) turn = std::round(turn / glm::radians(15.0f)) * glm::radians(15.0f);
					if (glm::length(to) > 0.005f) {
						world = DecalList::OnSurface(at, up, size * glm::vec3(grow, 1.0f, grow), turn);
						scene.SetWorldTransform(active, world);
					}
				}
			}
			m_OverPin = hot != Handle::None;
			m_Over = m_Over || m_OverPin;

			// Its outline on the surface, its top marked, and the two pins
			const auto screen = [&](const glm::vec3& local) { return projection.WorldToScreen(glm::vec3(world * glm::vec4(local, 1.0f))); };
			const glm::vec3 corners[] = { { -0.5f, 0.0f, -0.5f }, { 0.5f, 0.0f, -0.5f }, { 0.5f, 0.0f, 0.5f }, { -0.5f, 0.0f, 0.5f } };
			for (int i = 0; i < 4; i++) {
				const auto a = screen(corners[i]), b = screen(corners[(i + 1) % 4]);
				if (a && b) dl->AddLine(ToImVec2(*a), ToImVec2(*b), i == 0 ? kHot : kPin, i == 0 ? 2.5f : 1.5f);
			}
			corner = screen(corners[1]);
			const auto now = screen(glm::vec3(0.0f));
			if (now) {
				dl->AddCircleFilled(ToImVec2(*now), 7.0f, kEdge, 20);
				dl->AddCircleFilled(ToImVec2(*now), 5.0f, hot == Handle::Middle || m_Placing ? kHot : kPin, 20);
			}
			if (corner) {
				dl->AddRectFilled(ImVec2(corner->x - 6.0f, corner->y - 6.0f), ImVec2(corner->x + 6.0f, corner->y + 6.0f), kEdge, 2.0f);
				dl->AddRectFilled(ImVec2(corner->x - 4.0f, corner->y - 4.0f), ImVec2(corner->x + 4.0f, corner->y + 4.0f), hot == Handle::Corner ? kHot : kPin, 1.0f);
			}
			const char* tip = m_Placing ? "Click to leave it here" : m_Drag == Handle::None && hot == Handle::Middle ? "Slide it over the surfaces" : m_Drag == Handle::None && hot == Handle::Corner ? "Size and turn (Ctrl: every 15 degrees)" : nullptr;
			if (tip) {
				const ImVec2 text = ImGui::CalcTextSize(tip), at(mouse.x + 18.0f, mouse.y + 14.0f);
				dl->AddRectFilled(ImVec2(at.x - 6.0f, at.y - 3.0f), ImVec2(at.x + text.x + 6.0f, at.y + text.y + 3.0f), IM_COL32(20, 20, 24, 225), 4.0f);
				dl->AddText(at, IM_COL32(235, 235, 240, 255), tip);
			}
		}

		// The rest: a dot each, to select them
		if (!m_Placing && m_Drag == Handle::None)
			for (auto id : scene.GetAllEntitiesWith<TransformComponent, DecalComponent>()) {
				Entity e{ id, &scene };
				if (scene.IsHidden(id) || e == active) continue;
				const glm::vec3 at(scene.GetWorldTransform(e)[3]);
				const auto p = glm::distance(at, eye) < kSeenFrom ? projection.WorldToScreen(at) : std::nullopt;
				if (!p) continue;
				const bool over = input && !m_Over && glm::distance(*p, mouse) <= 8.0f;
				dl->AddCircleFilled(ToImVec2(*p), over ? 6.0f : 4.5f, kEdge, 16);
				dl->AddCircleFilled(ToImVec2(*p), over ? 4.5f : 3.0f, over ? kHot : kOther, 16);
				if (!over) continue;
				m_Over = true;
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) selection.Select(e);
			}
		dl->PopClipRect();
	}

}
