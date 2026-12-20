#include "stpch.h"
#include "ArmatureEditTool.h"

#include "Animation/Rig/BoneNames.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kPick = 9.0f;   // pixels

		// Moves one joint and the joints that sit on it (a parent's tail on its child's head)
		void MoveJoint(std::vector<Anim::ArmatureBone>& bones, int bone, bool tail, const glm::vec3& from, const glm::vec3& to) {
			const float eps = 1e-5f;
			for (auto& b : bones) {
				if (glm::length(b.Head - from) < eps) b.Head = to;
				if (glm::length(b.Tail - from) < eps) b.Tail = to;
			}
			Anim::ArmatureBone& own = bones[static_cast<size_t>(bone)];
			(tail ? own.Tail : own.Head) = to;
		}
	}

	void ArmatureEditTool::Update(Entity entity, const ViewportProjection& projection, bool canStart) {
		if (!entity || !entity.HasComponent<ArmatureComponent>()) { m_Dragging = false; return; }
		auto& arm = entity.GetComponent<ArmatureComponent>();
		auto& bones = arm.Bones;
		const glm::mat4 world = entity.GetScene()->GetWorldTransform(entity);
		const glm::mat4 toModel = glm::inverse(world);
		auto screen = [&](const glm::vec3& p) { return projection.WorldToScreen(glm::vec3(world * glm::vec4(p, 1.0f))); };

		const ImGuiIO& io = ImGui::GetIO();
		const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);

		// The joint under the mouse (the active bone's first)
		int hitBone = -1;
		bool hitTail = false;
		float best = kPick;
		for (int i = 0; i < static_cast<int>(bones.size()); i++)
			for (int end = 0; end < 2; end++) {
				const auto s = screen(end ? bones[static_cast<size_t>(i)].Tail : bones[static_cast<size_t>(i)].Head);
				if (!s) continue;
				const float d = glm::length(*s - mouse) - (i == arm.ActiveBone ? 1.0f : 0.0f);
				if (d < best) { best = d; hitBone = i; hitTail = end == 1; }
			}

		if (m_Dragging && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) { m_Dragging = false; arm.Changed(); }
		if (!m_Dragging && canStart && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hitBone >= 0) {
			m_Dragging = true;
			m_Bone = hitBone;
			m_Tail = hitTail;
			arm.ActiveBone = hitBone;
			m_Start = hitTail ? bones[static_cast<size_t>(hitBone)].Tail : bones[static_cast<size_t>(hitBone)].Head;
			const auto s = screen(m_Start);
			m_Grab = s ? mouse - *s : glm::vec2(0.0f);
		}
		if (m_Dragging && m_Bone >= 0 && m_Bone < static_cast<int>(bones.size())) {
			// In the plane through the joint facing the view
			Anim::ArmatureBone& b = bones[static_cast<size_t>(m_Bone)];
			const glm::vec3 current = m_Tail ? b.Tail : b.Head;
			const glm::vec3 worldJoint = glm::vec3(world * glm::vec4(current, 1.0f));
			if (const auto hit = projection.ScreenToPlane(mouse - m_Grab, worldJoint, -projection.ViewForward())) {
				const glm::vec3 to = glm::vec3(toModel * glm::vec4(*hit, 1.0f));
				if (glm::length(to - current) > 1e-7f) {
					MoveJoint(bones, m_Bone, m_Tail, current, to);
					// X-Axis Mirror: the other side's bone, its same end, mirrored
					if (MirrorX()) {
						const int other = Anim::FindBone(bones, Anim::MirrorBoneName(b.Name));
						if (other >= 0 && other != m_Bone) {
							Anim::ArmatureBone& o = bones[static_cast<size_t>(other)];
							const glm::vec3 oFrom = m_Tail ? o.Tail : o.Head;
							MoveJoint(bones, other, m_Tail, oFrom, glm::vec3(-to.x, to.y, to.z));
						}
						else if (other < 0 && std::abs(current.x) < 1e-4f) {
							// A middle bone stays in the middle
							MoveJoint(bones, m_Bone, m_Tail, to, glm::vec3(0.0f, to.y, to.z));
						}
					}
					arm.AppliedRevision = 0;   // the skeleton follows while dragging (the weights stay)
				}
			}
		}

		// Bones: a line head -> tail, joints as dots; the active one highlighted
		ImDrawList* draw = ImGui::GetWindowDrawList();
		for (int i = 0; i < static_cast<int>(bones.size()); i++) {
			const auto& b = bones[static_cast<size_t>(i)];
			const auto h = screen(b.Head), t = screen(b.Tail);
			if (!h || !t) continue;
			const bool active = i == arm.ActiveBone;
			const ImU32 line = active ? IM_COL32(255, 170, 60, 255) : (b.Deform ? IM_COL32(40, 40, 40, 220) : IM_COL32(110, 110, 110, 160));
			// A thin diamond: wide near the head, like Blender's octahedral bones
			const glm::vec2 d = *t - *h;
			const float len = glm::length(d);
			if (len > 2.0f) {
				const glm::vec2 n = glm::vec2(-d.y, d.x) / len * std::min(6.0f, len * 0.12f);
				const glm::vec2 mid = *h + d * 0.18f;
				const ImVec2 quad[4] = { ToImVec2(*h), ToImVec2(mid + n), ToImVec2(*t), ToImVec2(mid - n) };
				draw->AddConvexPolyFilled(quad, 4, active ? IM_COL32(255, 170, 60, 90) : IM_COL32(200, 200, 200, 70));
				draw->AddPolyline(quad, 4, line, ImDrawFlags_Closed, active ? 2.0f : 1.2f);
			}
			const bool hoverHead = hitBone == i && !hitTail, hoverTail = hitBone == i && hitTail;
			draw->AddCircleFilled(ToImVec2(*h), hoverHead ? 5.5f : 3.5f, hoverHead ? IM_COL32(255, 220, 120, 255) : line);
			draw->AddCircleFilled(ToImVec2(*t), hoverTail ? 5.5f : 3.0f, hoverTail ? IM_COL32(255, 220, 120, 255) : line);
		}
	}

}
