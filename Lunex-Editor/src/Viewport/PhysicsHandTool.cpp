#include "stpch.h"
#include "PhysicsHandTool.h"

#include "Editor/Selection/EntitySelection.h"
#include "Physics/PhysicsExplosion.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "UI/Icons/Icons.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kReach = 1000.0f;          // metres
		constexpr float kButton = 28.0f, kPadding = 6.0f, kGap = 3.0f, kSlider = 120.0f;
		constexpr float kSpin = 9.0f;              // radians per second for each step of the wheel
		constexpr int kWakeFrames = 12;
		constexpr float kBlowSpeed = 10.0f;        // m/s: a light thing does not fly out of sight
		constexpr ImU32 kAccent = IM_COL32(255, 160, 50, 255), kQuiet = IM_COL32(200, 200, 200, 170);

		const char* HintOf(PhysicsHandTool::Tool tool) {
			switch (tool) {
				case PhysicsHandTool::Tool::Select: return "Click to select, move it with the gizmo: it pushes what it meets";
				case PhysicsHandTool::Tool::Grab:   return "Drag to grab and throw   |   Wheel: nearer, farther   |   Shift + wheel: turn";
				case PhysicsHandTool::Tool::Push:   return "Click to hit";
				case PhysicsHandTool::Tool::Blast:  return "Click to blow up";
				case PhysicsHandTool::Tool::Cut:    return "Click a cable to cut it there";
			}
			return "";
		}
	}

	void PhysicsHandTool::SetTool(Tool tool) {
		if (tool != Tool::Grab) Cancel();
		m_Tool = tool;
	}

	void PhysicsHandTool::Cancel() {
		m_Grab.Drop();
		m_WakingFrames = 0;
	}

	void PhysicsHandTool::Update(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, bool simulating, bool paused, bool input) {
		m_Running = simulating;
		m_Over = false;
		if (!simulating) { Cancel(); return; }
		DrawBar(projection.GetRect(), paused);
		const ViewportProjection::Ray ray = projection.ScreenToRay(ToVec2(ImGui::GetMousePos()));
		// (Alt: the camera's)
		input = input && !m_Over && !ImGui::GetIO().KeyAlt;
		if (m_Tool == Tool::Grab) Hold(scene, selection, projection, ray, input);
		else if (m_Tool != Tool::Select) Hit(scene, projection, ray, input);
	}

	// ========================================================================
	// GRAB
	// ========================================================================

	void PhysicsHandTool::Hold(Scene& scene, EntitySelection& selection, const ViewportProjection& projection, const ViewportProjection::Ray& ray, bool input) {
		const ImGuiIO& io = ImGui::GetIO();
		const glm::vec3 eye(glm::inverse(projection.GetView())[3]), forward = projection.ViewForward();
		const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left);

		if (!m_Grab.IsHolding()) {
			m_Grab.Drop();
			if (!down) m_WakingFrames = 0;
			const bool waking = m_WakingFrames > 0;
			if (waking) m_WakingFrames--;
			if (!input && !waking) return;
			PhysicsGrab::Hit hit = PhysicsGrab::Look(scene, ray.Origin, ray.Direction, kReach);
			if (!waking && !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				if (hit.Moves && !down) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
				return;
			}
			if (m_Grab.Take(scene, hit)) {
				m_Depth = glm::dot(hit.Point - eye, forward);
				m_Spin = glm::vec3(0.0f);
				m_WakingFrames = 0;
				if (hit.Of) selection.Select(hit.Of);
			}
			// A character on its feet: it goes limp, and there is something to take in the next frames
			else if (!waking && hit.Of && hit.Of.HasComponent<RagdollComponent>() && !hit.Of.GetComponent<RagdollComponent>().Active) {
				hit.Of.GetComponent<RagdollComponent>().Active = true;
				m_WakingFrames = kWakeFrames;
			}
			return;
		}
		if (!down) { m_Grab.Drop(); return; }

		if (io.MouseWheel != 0.0f && !io.KeyShift) m_Depth = std::clamp(m_Depth * std::pow(1.12f, io.MouseWheel), projection.IsOrthographic() ? -kReach : 0.3f, kReach);
		// (Shift turns the wheel sideways in some systems)
		const float turn = io.KeyShift ? (io.MouseWheel != 0.0f ? io.MouseWheel : io.MouseWheelH) : 0.0f;
		m_Spin = turn != 0.0f ? projection.ViewUp() * (turn * kSpin) : m_Spin * std::exp(-io.DeltaTime * 7.0f);
		if (glm::length(m_Spin) < 0.2f) m_Spin = glm::vec3(0.0f);
		m_Grab.SetSpin(m_Spin);

		if (const auto target = projection.ScreenToPlane(ToVec2(ImGui::GetMousePos()), eye + forward * m_Depth, forward)) m_Grab.MoveTo(*target);
		if (!m_Grab.IsHolding()) return;

		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		const auto grip = projection.WorldToScreen(m_Grab.At());
		if (!grip) return;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddLine(ToImVec2(*grip), ImGui::GetMousePos(), IM_COL32(0, 0, 0, 120), 4.0f);
		dl->AddLine(ToImVec2(*grip), ImGui::GetMousePos(), kAccent, 2.0f);
		dl->AddCircleFilled(ToImVec2(*grip), 5.5f, IM_COL32(20, 20, 20, 200));
		dl->AddCircleFilled(ToImVec2(*grip), 4.0f, kAccent);
		char text[160];
		Entity held = m_Grab.Held();
		const std::string name = held && scene.IsEntityValid(held) ? held.GetComponent<TagComponent>().Tag : std::string();
		if (m_Grab.Mass() > 0.0f) std::snprintf(text, sizeof(text), "%s   %.*f kg", name.c_str(), m_Grab.Mass() < 10.0f ? 1 : 0, m_Grab.Mass());
		else std::snprintf(text, sizeof(text), "%s", name.c_str());
		Tell(projection, m_Grab.At(), text);
	}

	// ========================================================================
	// BLOWS
	// ========================================================================

	void PhysicsHandTool::Hit(Scene& scene, const ViewportProjection& projection, const ViewportProjection::Ray& ray, bool input) {
		if (!input) return;
		PhysicsGrab::Hit hit = PhysicsGrab::Look(scene, ray.Origin, ray.Direction, kReach);
		if (hit.Is == PhysicsGrab::Hit::Kind::Nothing) return;
		const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const auto at = projection.WorldToScreen(hit.Point);
		if (m_Tool == Tool::Push) {
			const bool feels = hit.Moves || (hit.Of && hit.Of.HasComponent<DestructibleComponent>());
			if (at) {
				dl->AddCircle(ToImVec2(*at), 9.0f, feels ? kAccent : kQuiet, 0, 2.0f);
				if (const auto end = projection.WorldToScreen(hit.Point + ray.Direction * 0.5f)) dl->AddLine(ToImVec2(*at), ToImVec2(*end), feels ? kAccent : kQuiet, 2.0f);
			}
			if (click) PhysicsGrab::Strike(scene, hit, ray.Direction * m_Blow, kBlowSpeed);
			return;
		}
		if (m_Tool == Tool::Cut) {
			const bool rope = hit.Is == PhysicsGrab::Hit::Kind::Cable;
			if (at) for (float side : { -1.0f, 1.0f }) dl->AddLine(ImVec2(at->x - 8.0f, at->y - 8.0f * side), ImVec2(at->x + 8.0f, at->y + 8.0f * side), rope ? kAccent : kQuiet, 2.0f);
			if (rope && click) hit.Of.GetComponent<CableComponent>().CutRequested = hit.Along;
			return;
		}
		// What the blast reaches: three rings around the point
		for (int axis = 0; axis < 3; axis++) {
			glm::vec3 a(0.0f), b(0.0f);
			a[(axis + 1) % 3] = m_Radius;
			b[(axis + 2) % 3] = m_Radius;
			std::optional<glm::vec2> before;
			for (int i = 0; i <= 48; i++) {
				const float t = static_cast<float>(i) / 48.0f * 6.2831853f;
				const auto now = projection.WorldToScreen(hit.Point + a * std::cos(t) + b * std::sin(t));
				if (now && before) dl->AddLine(ToImVec2(*before), ToImVec2(*now), axis == 1 ? kAccent : IM_COL32(255, 160, 50, 110), axis == 1 ? 2.0f : 1.0f);
				before = now;
			}
		}
		if (at) dl->AddCircleFilled(ToImVec2(*at), 4.0f, kAccent);
		// (from a little over the surface, so that it does not go under what stands there)
		if (click) PhysicsExplosion::Push(scene, hit.Point + hit.Normal * 0.1f, m_Radius, m_Blast, 0.3f);
	}

	// ========================================================================
	// WHAT IS SEEN OF IT
	// ========================================================================

	void PhysicsHandTool::Tell(const ViewportProjection& projection, const glm::vec3& at, const char* text) const {
		const auto pixel = projection.WorldToScreen(at);
		if (!pixel || !*text) return;
		const ImVec2 size = ImGui::CalcTextSize(text), from(pixel->x + 14.0f, pixel->y - size.y - 12.0f);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(ImVec2(from.x - 6.0f, from.y - 3.0f), ImVec2(from.x + size.x + 6.0f, from.y + size.y + 3.0f), IM_COL32(20, 20, 24, 215), 4.0f);
		dl->AddText(from, IM_COL32(235, 235, 235, 255), text);
	}

	void PhysicsHandTool::DrawBar(const ViewportRect& viewport, bool paused) {
		using namespace UI;
		if (viewport.Size().x < 420.0f || viewport.Size().y < 160.0f) return;
		struct Entry { Tool Is; Icon Glyph; const char* Tip; };
		const Entry entries[] = {
			{ Tool::Select, Icon::BoxSelect, "Select: choose entities, and move them with the gizmo (1 to 4) or G, R, S.\nThey push the bodies, the smoke and the water they meet" },
			{ Tool::Grab, Icon::Hand, "Grab: drag anything that moves (bodies, pieces, characters, soft bodies, cloth, cables) and throw it" },
			{ Tool::Push, Icon::Punch, "Push: a blow where you click. It breaks what can break" },
			{ Tool::Blast, Icon::Burst, "Blast: an explosion where you click" },
			{ Tool::Cut, Icon::Cut, "Cut: a cable, where you click. What it held falls" },
		};
		const char* hint = paused ? "Paused: it moves when it goes on" : HintOf(m_Tool);
		// (as wide with every tool: the buttons stay where they are)
		const float fixed = kPadding * 2.0f + kButton * 5.0f + kGap * 4.0f;
		float width = fixed + (kSlider + 10.0f) * 2.0f + ImGui::CalcTextSize(HintOf(Tool::Blast)).x;
		for (const Entry& entry : entries) width = std::max(width, fixed + ImGui::CalcTextSize(HintOf(entry.Is)).x);
		width += 20.0f;
		const bool told = width < viewport.Size().x - 40.0f;
		if (!told) width = fixed + (kSlider + 10.0f) * 2.0f;
		const ImVec2 from(viewport.Min.x + (viewport.Size().x - width) * 0.5f, viewport.Max.y - kButton - kPadding * 2.0f - 12.0f);
		const ImVec2 to(from.x + width, from.y + kButton + kPadding * 2.0f);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(from, to, IM_COL32(30, 30, 30, 215), 6.0f);
		dl->AddRect(from, to, IM_COL32(70, 70, 70, 160), 6.0f);
		m_Over = ImGui::IsMouseHoveringRect(from, to);

		const ImVec2 cursor = ImGui::GetCursorScreenPos();
		ImGui::PushID("##PhysicsHand");
		ImGui::SetCursorScreenPos(ImVec2(from.x + kPadding, from.y + kPadding));
		for (int i = 0; i < 5; i++) {
			if (i) ImGui::SameLine(0.0f, kGap);
			IconButtonProps props;
			props.Size = kButton;
			props.Selected = m_Tool == entries[i].Is;
			props.Tooltip = entries[i].Tip;
			ImGui::PushID(i);
			if (IconButton("tool", entries[i].Glyph, props)) SetTool(entries[i].Is);
			ImGui::PopID();
		}
		const float line = from.y + (to.y - from.y - ImGui::GetFrameHeight()) * 0.5f;
		float x = from.x + kPadding + kButton * 5.0f + kGap * 4.0f + 10.0f;
		const auto slider = [&](const char* id, float* value, float least, float most, const char* format, const char* tip) {
			ImGui::SetCursorScreenPos(ImVec2(x, line));
			ImGui::SetNextItemWidth(kSlider);
			ImGui::SliderFloat(id, value, least, most, format, ImGuiSliderFlags_Logarithmic);
			if (ImGui::IsItemActive()) m_Over = true;
			if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", tip);
			x += kSlider + 10.0f;
		};
		if (m_Tool == Tool::Push) slider("##blow", &m_Blow, 1.0f, 5000.0f, "Force %.0f", "Impulse of the blow, N s (kg times the m/s it gives)");
		if (m_Tool == Tool::Blast) {
			slider("##blast", &m_Blast, 1.0f, 10000.0f, "Force %.0f", "Impulse in the middle, N s");
			slider("##radius", &m_Radius, 0.5f, 50.0f, "Radius %.1f m", "How far it reaches");
		}
		if (told) dl->AddText(ImVec2(x, from.y + (to.y - from.y - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(190, 190, 190, 255), hint);
		ImGui::PopID();
		ImGui::SetCursorScreenPos(cursor);
		ImGui::Dummy(ImVec2(0.0f, 0.0f));
	}

}
