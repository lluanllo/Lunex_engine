#include "stpch.h"
#include "JointTool.h"

#include "Editor/Entities/JointSetup.h"
#include "Editor/Selection/EntitySelection.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <vector>

namespace Lunex {

	namespace {
		constexpr ImU32 kJoint = IM_COL32(255, 176, 72, 255), kReach = IM_COL32(255, 176, 72, 48), kHot = IM_COL32(255, 235, 190, 255), kEdge = IM_COL32(15, 15, 18, 210), kOther = IM_COL32(120, 200, 255, 220);
		constexpr float kNear = 12.0f, kSnap = 12.0f;   // pixels
		using Type = JointComponent::JointType;

		void Label(ImDrawList* dl, const glm::vec2& p, const char* text) {
			const ImVec2 size = ImGui::CalcTextSize(text), at(p.x - size.x * 0.5f, p.y - size.y - 14.0f);
			dl->AddRectFilled(ImVec2(at.x - 6.0f, at.y - 3.0f), ImVec2(at.x + size.x + 6.0f, at.y + size.y + 3.0f), IM_COL32(20, 20, 24, 225), 4.0f);
			dl->AddText(at, IM_COL32(235, 235, 240, 255), text);
		}

		// The point of the line (from, axis) that is nearest to the ray of a pixel, from `from`
		std::optional<float> Along(const ViewportProjection& projection, const glm::vec2& pixel, const glm::vec3& from, const glm::vec3& axis) {
			const auto ray = projection.ScreenToRay(pixel);
			const glm::vec3 w = from - ray.Origin;
			const float c = glm::dot(axis, ray.Direction), n = 1.0f - c * c;
			if (n < 1e-4f) return std::nullopt;
			return (c * glm::dot(ray.Direction, w) - glm::dot(axis, w)) / n;
		}

		glm::vec3 Turned(const glm::vec3& v, const glm::vec3& axis, float radians) {
			return v * std::cos(radians) + glm::cross(axis, v) * std::sin(radians) + axis * glm::dot(axis, v) * (1.0f - std::cos(radians));
		}
	}

	void JointTool::Cancel() {
		m_Entity = {};
		m_Drag = Handle::None;
		m_Over = false;
	}

	void JointTool::Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool input) {
		m_Over = false;
		Entity active = selection.GetActive();
		if (!active || !active.HasComponent<JointComponent>() || scene.IsHidden(active)) { Cancel(); return; }
		if (active != m_Entity) { Cancel(); m_Entity = active; }

		auto& joint = active.GetComponent<JointComponent>();
		const glm::mat4 world = scene.GetWorldTransform(active);
		const JointSetup::LocalBox box = JointSetup::BoxOf(active);
		const glm::vec3 middle(world * glm::vec4(box.Middle(), 1.0f));
		const ViewportRect& rect = projection.GetRect();
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
		const bool turns = joint.Type == Type::Hinge, slides = joint.Type == Type::Slider, cone = joint.Type == Type::BallSocket && joint.UseLimits;
		const bool hasAxis = turns || slides || cone;
		const bool free = ImGui::GetIO().KeyCtrl;

		glm::vec3 anchor = JointSetup::AnchorOf(scene, active), axis = JointSetup::AxisOf(scene, active);
		const auto place = projection.WorldToScreen(anchor);
		if (!place) { m_Drag = Handle::None; return; }
		// (about 90 pixels long wherever it is)
		const float unit = glm::distance(projection.WorldToScreen(anchor + projection.ViewRight()).value_or(*place + glm::vec2(1.0f, 0.0f)), *place);
		const float length = 90.0f / std::max(unit, 1e-3f);

		// Where the limits are: on an arc for what turns, from where its middle is now; along the axis for what slides
		glm::vec3 zero = middle - anchor;
		zero -= axis * glm::dot(zero, axis);
		if (glm::length(zero) < 1e-3f) zero = glm::cross(axis, std::abs(axis.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f));
		zero = glm::normalize(zero);
		const auto reach = [&](float limit) { return turns ? anchor + Turned(zero, axis, glm::radians(limit)) * length : anchor + axis * limit; };

		struct Point { Handle Which; std::optional<glm::vec2> Screen; };
		const auto points = [&] {
			std::vector<Point> out{ { Handle::Anchor, projection.WorldToScreen(anchor) } };
			if (hasAxis) out.push_back({ Handle::Axis, projection.WorldToScreen(anchor + axis * length) });
			if ((turns || slides) && joint.UseLimits) {
				out.push_back({ Handle::Lower, projection.WorldToScreen(reach(joint.LowerLimit)) });
				out.push_back({ Handle::Upper, projection.WorldToScreen(reach(joint.UpperLimit)) });
			}
			return out;
		};

		Handle hot = m_Drag;
		if (hot == Handle::None && input) {
			float nearest = kNear;
			glm::vec2 at(0.0f);
			// (the last ones win: a limit at 0 of a slider is over its anchor)
			for (const Point& p : points()) if (p.Screen) if (const float d = glm::distance(*p.Screen, mouse); d <= nearest) { nearest = d; hot = p.Which; at = *p.Screen; }
			if (hot != Handle::None && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { m_Drag = hot; m_Grab = at - mouse; }
		}

		std::vector<glm::vec2> snaps;
		if (m_Drag != Handle::None) {
			const glm::vec2 pixel = mouse + m_Grab;
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Drag = Handle::None;
			else if (m_Drag == Handle::Anchor) {
				glm::vec3 local(0.0f);
				float nearest = kSnap;
				bool snapped = false;
				for (int i = 0; i < 27; i++) {
					const glm::vec3 p = glm::mix(box.Min, box.Max, glm::vec3(i % 3, i / 3 % 3, i / 9) * 0.5f);
					const auto s = projection.WorldToScreen(glm::vec3(world * glm::vec4(p, 1.0f)));
					if (!s) continue;
					snaps.push_back(*s);
					// (of two that are seen in the same place, the one in front)
					const float d = glm::distance(*s, pixel) + 1e-3f * glm::distance(projection.ScreenToRay(*s).Origin, glm::vec3(world * glm::vec4(p, 1.0f)));
					if (!free && d < nearest) { nearest = d; local = p; snapped = true; }
				}
				if (!snapped) {
					if (const auto p = projection.ScreenToPlane(pixel, anchor, projection.ViewForward())) { local = glm::vec3(glm::inverse(world) * glm::vec4(*p, 1.0f)); snapped = true; }
				}
				if (snapped) joint.Anchor = local;
			}
			else if (m_Drag == Handle::Axis) {
				// On the ball around the anchor, on the side of it where the tip is
				const auto ray = projection.ScreenToRay(pixel);
				const glm::vec3 w = ray.Origin - anchor;
				const float b = glm::dot(w, ray.Direction), c = glm::dot(w, w) - length * length, under = b * b - c;
				glm::vec3 way;
				if (under > 0.0f) way = w + ray.Direction * (-b + (glm::dot(axis, ray.Direction) > 0.0f ? 1.0f : -1.0f) * std::sqrt(under));
				else way = w - ray.Direction * b;
				if (glm::length(way) > 1e-4f) {
					way = glm::normalize(way);
					glm::mat3 turn;
					for (int i = 0; i < 3; i++) turn[i] = glm::normalize(glm::vec3(world[i]));
					if (!free)
						for (int i = 0; i < 6; i++) {
							glm::vec3 to = i < 3 ? turn[i] : glm::vec3(i == 3, i == 4, i == 5);
							if (glm::dot(to, way) < 0.0f) to = -to;
							if (glm::dot(to, way) > 0.985f) { way = to; break; }   // 10 degrees
						}
					joint.Axis = glm::normalize(glm::transpose(turn) * way);
					for (int i = 0; i < 3; i++) if (std::abs(joint.Axis[i]) < 1e-4f) joint.Axis[i] = 0.0f;
				}
			}
			else {
				std::optional<float> value;
				if (slides) {
					value = Along(projection, pixel, anchor, axis);
					if (value) value = free ? *value : std::round(*value * 20.0f) / 20.0f;
				}
				else if (const auto p = projection.ScreenToPlane(pixel, anchor, axis)) {
					const glm::vec3 d = *p - anchor;
					float& now = m_Drag == Handle::Lower ? joint.LowerLimit : joint.UpperLimit;
					float degrees = glm::degrees(std::atan2(glm::dot(d, glm::cross(axis, zero)), glm::dot(d, zero)));
					// (past half a turn it goes on the way it came)
					if (degrees - now > 180.0f) degrees -= 360.0f; else if (degrees - now < -180.0f) degrees += 360.0f;
					value = std::clamp(free ? degrees : std::round(degrees / 5.0f) * 5.0f, -180.0f, 180.0f);
				}
				if (value && std::abs(*value) < 10000.0f) {
					if (m_Drag == Handle::Lower) joint.LowerLimit = std::min(*value, joint.UpperLimit);
					else joint.UpperLimit = std::max(*value, joint.LowerLimit);
				}
			}
			anchor = JointSetup::AnchorOf(scene, active);
			axis = JointSetup::AxisOf(scene, active);
		}
		m_Over = hot != Handle::None;

		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->PushClipRect(ToImVec2(rect.Min), ToImVec2(rect.Max), true);
		const auto line = [&](const glm::vec3& a, const glm::vec3& b, ImU32 color, float thick) {
			const auto pa = projection.WorldToScreen(a), pb = projection.WorldToScreen(b);
			if (pa && pb) dl->AddLine(ToImVec2(*pa), ToImVec2(*pb), color, thick);
		};
		const auto at = projection.WorldToScreen(anchor);

		// What it is tied to
		Entity other = joint.ConnectedEntity ? scene.GetEntityByUUID(joint.ConnectedEntity) : Entity{};
		if (other) {
			const glm::vec3 far_ = joint.Type == Type::Rope ? glm::vec3(scene.GetWorldTransform(other)[3]) : glm::vec3(scene.GetWorldTransform(other) * glm::vec4(JointSetup::BoxOf(other).Middle(), 1.0f));
			line(anchor, far_, kOther, 1.5f);
			if (const auto p = projection.WorldToScreen(far_)) {
				dl->AddCircle(ToImVec2(*p), 5.0f, kOther, 16, 1.5f);
				dl->AddText(ImVec2(p->x + 9.0f, p->y - 8.0f), kOther, other.GetName().c_str());
			}
		}
		else if (joint.Type == Type::Rope) line(anchor, anchor + glm::vec3(0.0f, joint.RopeLength, 0.0f), kOther, 1.5f);

		if (hasAxis) line(anchor - axis * length * (turns ? 0.5f : 0.0f), anchor + axis * length, kJoint, 2.0f);
		if (turns && joint.UseLimits) {
			// The piece of a disc it goes over
			ImVec2 fan[50];
			int count = 0;
			if (at) fan[count++] = ToImVec2(*at);
			for (int i = 0; i <= 48; i++)
				if (const auto p = projection.WorldToScreen(reach(glm::mix(joint.LowerLimit, joint.UpperLimit, static_cast<float>(i) / 48.0f)))) fan[count++] = ToImVec2(*p);
			// (smoothed, the edges between its triangles would be seen)
			const ImDrawListFlags flags = dl->Flags;
			dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
			for (int i = 1; i + 1 < count; i++) dl->AddTriangleFilled(fan[0], fan[i], fan[i + 1], kReach);
			dl->Flags = flags;
			dl->AddPolyline(fan, count, kJoint, ImDrawFlags_Closed, 1.5f);
		}
		if (slides && joint.UseLimits) line(reach(joint.LowerLimit), reach(joint.UpperLimit), kJoint, 5.0f);
		if (cone)
			for (int i = 0; i < 24; i++) {
				const float limit = glm::radians(std::max(std::abs(joint.LowerLimit), std::abs(joint.UpperLimit)));
				const glm::vec3 side = glm::normalize(glm::cross(axis, std::abs(axis.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
				const auto rim = [&](int k) { return anchor + Turned(Turned(axis, side, limit), axis, glm::two_pi<float>() * static_cast<float>(k) / 24.0f) * length * 0.8f; };
				line(rim(i), rim(i + 1), kJoint, 1.5f);
				if (i % 6 == 0) line(anchor, rim(i), kJoint, 1.0f);
			}
		if (joint.UseMotor && (turns || slides)) {
			// The way the motor takes it
			const float way = joint.MotorSpeed < 0.0f ? -1.0f : 1.0f;
			glm::vec3 last(0.0f), tip(0.0f);
			for (int i = 0; i <= 12; i++) {
				const float t = static_cast<float>(i) / 12.0f * way;
				last = tip;
				tip = turns ? anchor + Turned(zero, axis, t * 1.6f) * length * 0.55f : anchor + axis * (t * length * 0.6f) + zero * length * 0.15f;
				if (i) line(last, tip, IM_COL32(130, 235, 140, 255), 2.5f);
			}
			const auto a = projection.WorldToScreen(last), b = projection.WorldToScreen(tip);
			if (a && b && glm::distance(*a, *b) > 0.1f) {
				const glm::vec2 d = glm::normalize(*b - *a), n(-d.y, d.x);
				dl->AddTriangleFilled(ToImVec2(*b + d * 9.0f), ToImVec2(*b + n * 6.0f), ToImVec2(*b - n * 6.0f), IM_COL32(130, 235, 140, 255));
			}
		}
		for (const glm::vec2& p : snaps) dl->AddCircleFilled(ToImVec2(p), 2.5f, IM_COL32(255, 255, 255, 170));

		for (const Point& p : points()) {
			if (!p.Screen) continue;
			const bool over = p.Which == hot;
			const float radius = over ? 7.0f : 5.5f;
			dl->AddCircleFilled(ToImVec2(*p.Screen), radius + 2.0f, kEdge, 24);
			dl->AddCircleFilled(ToImVec2(*p.Screen), radius, over ? kHot : kJoint, 24);
			if (p.Which == Handle::Lower || p.Which == Handle::Upper) dl->AddCircleFilled(ToImVec2(*p.Screen), radius - 2.5f, kEdge, 24);
			if (!over) continue;
			char text[96];
			switch (hot) {
				case Handle::Anchor: std::snprintf(text, sizeof(text), "Anchor  (Ctrl: free)"); break;
				case Handle::Axis: std::snprintf(text, sizeof(text), "%s  (Ctrl: free)", turns ? "Turns about" : slides ? "Moves along" : "Points to"); break;
				default: {
					const float value = hot == Handle::Lower ? joint.LowerLimit : joint.UpperLimit;
					if (slides) std::snprintf(text, sizeof(text), "%s %.2f m", hot == Handle::Lower ? "From" : "To", value);
					else std::snprintf(text, sizeof(text), "%s %.0f\xC2\xB0", hot == Handle::Lower ? "From" : "To", value);
				}
			}
			Label(dl, *p.Screen, text);
		}
		dl->PopClipRect();
	}

}
