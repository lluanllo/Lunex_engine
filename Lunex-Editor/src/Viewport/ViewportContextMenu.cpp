#include "stpch.h"
#include "ViewportContextMenu.h"

#include "Editor/Selection/EntitySelection.h"
#include "Editor/Entities/EntityOperations.h"
#include "Editor/Entities/EntityCreateMenu.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr const char* kEntityMenu = "##ViewportEntityMenu";
		constexpr const char* kAddMenu = "##ViewportAddMenu";
	}

	void ViewportContextMenu::Open(Entity hovered, EntitySelection& selection, const ViewportProjection& projection) {
		m_OnEntity = static_cast<bool>(hovered);
		if (m_OnEntity) {
			// The menu works on the selection; right-clicking outside of it selects the entity
			if (!selection.Contains(hovered)) selection.Select(hovered);
			ImGui::OpenPopup(kEntityMenu);
			m_Open = true;
			return;
		}
		// New entities land on the ground under the mouse (or in front of the camera)
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
		const auto ground = projection.ScreenToPlane(mouse, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		const auto ray = projection.ScreenToRay(mouse);
		m_PlaceAt = ground && glm::length(*ground - ray.Origin) < 500.0f ? *ground : ray.Origin + ray.Direction * 5.0f;
		ImGui::OpenPopup(kAddMenu);
		m_Open = true;
	}

	ViewportCommand ViewportContextMenu::Draw(const Ref<Scene>& scene, EntitySelection& selection, EntityOperations& ops) {
		ViewportCommand command = ViewportCommand::None;
		m_Open = false;
		if (!scene) return command;

		if (ImGui::BeginPopup(kAddMenu)) {
			m_Open = true;
			ImGui::TextDisabled("Add");
			ImGui::Separator();
			EntityCreateMenu::Draw(*scene, selection, ops, m_PlaceAt);
			ImGui::EndPopup();
		}

		if (!ImGui::BeginPopup(kEntityMenu)) return command;
		m_Open = true;
		selection.Validate();
		if (selection.IsEmpty()) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return command; }
		Entity active = selection.GetActive();
		ImGui::TextDisabled("%s", selection.Count() == 1 ? active.GetName().c_str() : (std::to_string(selection.Count()) + " entities").c_str());
		ImGui::Separator();

		if (ImGui::MenuItem("Move", "G")) command = ViewportCommand::Move;
		if (ImGui::MenuItem("Rotate", "R")) command = ViewportCommand::Rotate;
		if (ImGui::MenuItem("Scale", "S")) command = ViewportCommand::Scale;
		if (ImGui::MenuItem("Frame Selected", "F")) command = ViewportCommand::Focus;
		ImGui::Separator();
		if (ImGui::MenuItem("Duplicate", "Shift+D")) { ops.DuplicateSelection(); command = ViewportCommand::Move; }
		if (ImGui::MenuItem("Instance", "Alt+D")) { ops.InstanceSelection(); command = ViewportCommand::Move; }
		if (ImGui::MenuItem("Duplicate in Place", "Ctrl+D")) ops.DuplicateSelection();
		ImGui::Separator();
		if (ImGui::MenuItem("Create Prefab")) ops.CreatePrefab(active);
		if (ImGui::BeginMenu("Parent")) {
			if (ImGui::MenuItem("To Active", nullptr, false, selection.Count() > 1)) {
				std::vector<Entity> others;
				for (Entity e : selection.GetTopLevel()) if (e != active) others.push_back(e);
				ops.Parent(others, active);
			}
			if (ImGui::MenuItem("Clear Parent")) ops.ParentSelectionTo({});
			if (ImGui::MenuItem("Select Children")) ops.SelectChildren();
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem("Group", "Ctrl+G")) ops.GroupSelection();
		if (active.HasComponent<GroupComponent>() && ImGui::MenuItem("Ungroup", "Alt+G")) ops.Ungroup(active);
		if (ImGui::BeginMenu("Reset Transform")) {
			if (ImGui::MenuItem("Location")) ops.ResetTransforms(true, false, false);
			if (ImGui::MenuItem("Rotation")) ops.ResetTransforms(false, true, false);
			if (ImGui::MenuItem("Scale")) ops.ResetTransforms(false, false, true);
			if (ImGui::MenuItem("All")) ops.ResetTransforms(true, true, true);
			ImGui::EndMenu();
		}
		ImGui::Separator();
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.35f, 0.35f, 1.0f));
		if (ImGui::MenuItem("Delete", "X")) ops.DeleteSelection();
		if (ImGui::MenuItem("Delete Hierarchy")) ops.DeleteSelectionWithChildren();
		ImGui::PopStyleColor();
		ImGui::EndPopup();
		return command;
	}

}
