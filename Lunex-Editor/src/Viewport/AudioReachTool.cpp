#include "stpch.h"
#include "AudioReachTool.h"

#include "Editor/Selection/EntitySelection.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/AudioSystem.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Lunex {

	namespace {
		constexpr ImU32 kSound = IM_COL32(245, 128, 143, 255), kZone = IM_COL32(140, 191, 245, 255), kHot = IM_COL32(255, 235, 190, 255), kEdge = IM_COL32(15, 15, 18, 210);
		constexpr float kReach = 12.0f;

		// How far along the line (from, axis) the mouse is. It is first taken to the line as seen on screen: on a line
		// that goes away from the camera, a few pixels to one side of it would be metres. Nullopt: past its vanishing point
		std::optional<float> Along(const ViewportProjection& projection, const glm::vec2& mouse, const glm::vec3& from, const glm::vec3& axis, float now) {
			const auto a = projection.WorldToScreen(from), b = projection.WorldToScreen(from + axis * std::max(now, 0.5f));
			if (!a || !b || glm::length(*b - *a) < 1.0f) return std::nullopt;
			const glm::vec2 along = glm::normalize(*b - *a);
			const float pixels = glm::dot(mouse - *a, along);
			if (pixels <= 0.0f) return 0.0f;
			const ViewportProjection::Ray ray = projection.ScreenToRay(*a + along * pixels);
			const glm::vec3 w = from - ray.Origin;
			const float c = glm::dot(axis, ray.Direction), n = 1.0f - c * c;
			if (n < 1e-8f) return std::nullopt;
			const float distance = (c * glm::dot(ray.Direction, w) - glm::dot(axis, w)) / n;
			return distance >= 0.0f && distance < 100000.0f ? std::optional<float>(distance) : std::nullopt;
		}

		void Label(ImDrawList* dl, const glm::vec2& p, const char* text) {
			const ImVec2 size = ImGui::CalcTextSize(text), at(p.x - size.x * 0.5f, p.y - size.y - 14.0f);
			dl->AddRectFilled(ImVec2(at.x - 6.0f, at.y - 3.0f), ImVec2(at.x + size.x + 6.0f, at.y + size.y + 3.0f), IM_COL32(20, 20, 24, 225), 4.0f);
			dl->AddText(at, IM_COL32(235, 235, 240, 255), text);
		}
	}

	void AudioReachTool::Cancel() {
		m_Entity = {};
		m_Placed = false;
		m_Drag = -1;
		m_Over = false;
	}

	void AudioReachTool::Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool input) {
		m_Over = false;
		Entity active = selection.GetActive();
		const bool source = active && active.HasComponent<AudioSourceComponent>(), zone = active && !source && active.HasComponent<AudioReverbZoneComponent>();
		if (!source && !zone) { Cancel(); return; }
		if (active != m_Entity) { Cancel(); m_Entity = active; }

		AudioSpatial spatial;
		float reach[2];
		if (source) {
			spatial = AudioSystem::SpatialOf(active.GetComponent<AudioSourceComponent>());
			if (!spatial.Enabled) { m_Drag = -1; return; }
			reach[0] = spatial.MinDistance;
			reach[1] = spatial.MaxDistance;
		}
		else {
			const auto& z = active.GetComponent<AudioReverbZoneComponent>();
			reach[0] = z.Radius;
			reach[1] = z.Radius + z.Falloff;
		}

		const glm::vec3 center = glm::vec3(scene.GetWorldTransform(active)[3]);
		const ViewportRect& rect = projection.GetRect();
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());

		// The handles go on the ring on the floor, on the side where both of them are seen. They stay there while they are
		if (m_Drag < 0) {
			glm::vec3 right = projection.ViewRight();
			right.y = 0.0f;
			right = glm::length(right) > 1e-3f ? glm::normalize(right) : glm::vec3(1.0f, 0.0f, 0.0f);
			const glm::vec3 side(-right.z, 0.0f, right.x);
			auto seen = [&](const glm::vec3& axis) {
				int count = 0;
				for (float r : reach) if (const auto p = projection.WorldToScreen(center + axis * r); p && rect.Contains(*p)) count++;
				return count;
			};
			int best = m_Placed ? seen(m_Axis) : -1;
			for (const glm::vec3& axis : { right, -right, side, -side })
				if (const int count = seen(axis); count > best) { best = count; m_Axis = axis; }
			m_Placed = true;
		}

		std::optional<glm::vec2> handle[2];
		for (int i = 0; i < 2; i++) handle[i] = projection.WorldToScreen(center + m_Axis * reach[i]);

		int hot = m_Drag;
		if (hot < 0 && input) {
			float nearest = kReach;
			for (int i = 0; i < 2; i++)
				if (handle[i]) if (const float d = glm::length(*handle[i] - mouse); d < nearest) { nearest = d; hot = i; }
			if (hot >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				m_Drag = hot;
				m_Grab = reach[hot] - Along(projection, mouse, center, m_Axis, reach[hot]).value_or(reach[hot]);
			}
		}

		if (m_Drag >= 0) {
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Drag = -1;
			else if (const auto at = Along(projection, mouse, center, m_Axis, reach[m_Drag])) {
				float value = std::max(*at + m_Grab, 0.1f);
				if (ImGui::GetIO().KeyCtrl) value = std::max(std::round(value * 2.0f) * 0.5f, 0.5f);
				// Full volume never ends past where it is no longer heard: the other one is pushed
				reach[m_Drag] = value;
				if (m_Drag == 0) reach[1] = std::max(reach[1], value);
				else reach[0] = std::min(reach[0], value);
				if (source) {
					auto& c = active.GetComponent<AudioSourceComponent>();
					if (!c.Override && std::abs(value - (m_Drag ? spatial.MaxDistance : spatial.MinDistance)) > 1e-3f) AudioSystem::TakeOwnSettings(c);
					if (c.Override) { c.MinDistance = reach[0]; c.MaxDistance = reach[1]; }
				}
				else {
					auto& z = active.GetComponent<AudioReverbZoneComponent>();
					z.Radius = reach[0];
					z.Falloff = reach[1] - reach[0];
				}
				handle[0] = projection.WorldToScreen(center + m_Axis * reach[0]);
				handle[1] = projection.WorldToScreen(center + m_Axis * reach[1]);
			}
		}
		m_Over = hot >= 0;

		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->PushClipRect(ToImVec2(rect.Min), ToImVec2(rect.Max), true);
		const ImU32 color = source ? kSound : kZone;
		if (hot >= 0)
			if (const auto from = projection.WorldToScreen(center); from && handle[hot]) dl->AddLine(ToImVec2(*from), ToImVec2(*handle[hot]), color, 1.5f);
		for (int i = 0; i < 2; i++) {
			if (!handle[i]) continue;
			const float radius = i == hot ? 7.0f : 5.5f;
			dl->AddCircleFilled(ToImVec2(*handle[i]), radius + 2.0f, kEdge, 24);
			dl->AddCircleFilled(ToImVec2(*handle[i]), radius, i == hot ? kHot : color, 24);
			if (i == 1) dl->AddCircleFilled(ToImVec2(*handle[i]), radius - 2.5f, kEdge, 24);   // hollow: the end
		}
		if (hot >= 0 && handle[hot]) {
			char text[96];
			const char* what = source ? (hot ? "Silent from" : "Full volume up to") : (hot ? "No reverb from" : "Full reverb up to");
			snprintf(text, sizeof(text), "%s %.1f m%s", what, reach[hot], source && !active.GetComponent<AudioSourceComponent>().Override ? "  (from its asset)" : "");
			Label(dl, *handle[hot], text);
		}
		dl->PopClipRect();
	}

}
