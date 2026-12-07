#include "stpch.h"
#include "ViewportContextMenu.h"

#include "Editor/Selection/EntitySelection.h"
#include "Editor/Entities/EntityOperations.h"
#include "Editor/Entities/EntityCreateMenu.h"
#include "Editor/Entities/EntityIcons.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/UICore.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr const char* kEntityMenu = "##ViewportEntityMenu";
		constexpr const char* kAddMenu = "##ViewportAddMenu";
	}

	namespace {
		using UI::Icon;
		namespace ContextMenu = UI::ContextMenu;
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

		if (ContextMenu::Begin(kAddMenu)) {
			m_Open = true;
			ContextMenu::Header(UI::Icon::Plus, UI::Colors::Primary().ToImU32(), "Add", "At the mouse position");
			EntityCreateMenu::Draw(*scene, selection, ops, m_PlaceAt);
			ContextMenu::End();
		}

		if (!ContextMenu::Begin(kEntityMenu)) return command;
		m_Open = true;
		selection.Validate();
		if (selection.IsEmpty()) { ImGui::CloseCurrentPopup(); ContextMenu::End(); return command; }
		command = DrawEntityMenu(selection, ops);
		ContextMenu::End();
		return command;
	}

	ViewportCommand ViewportContextMenu::DrawEntityMenu(EntitySelection& selection, EntityOperations& ops) {
		ViewportCommand command = ViewportCommand::None;
		Entity active = selection.GetActive();
		const size_t count = selection.Count();
		const Icon kind = EntityIcons::IconOf(active);
		ContextMenu::Header(kind, EntityIcons::ColorOf(kind), count == 1 ? active.GetName() : std::to_string(count) + " entities",
			count == 1 ? EntityIcons::KindOf(active) : std::string("Active: ") + active.GetName());

		// Quick transform tools
		if (ContextMenu::ToolButton("##move", Icon::Move, "Move (G)")) command = ViewportCommand::Move;
		ImGui::SameLine(0.0f, 6.0f);
		if (ContextMenu::ToolButton("##rotate", Icon::Rotate, "Rotate (R)")) command = ViewportCommand::Rotate;
		ImGui::SameLine(0.0f, 6.0f);
		if (ContextMenu::ToolButton("##scale", Icon::Scale, "Scale (S)")) command = ViewportCommand::Scale;
		ImGui::SameLine(0.0f, 6.0f);
		if (ContextMenu::ToolButton("##focus", Icon::Frame, "Frame Selected (F)")) command = ViewportCommand::Focus;
		ImGui::Separator();

		ContextMenu::Section("EDIT");
		if (ContextMenu::Item("Duplicate", Icon::Duplicate, "Shift+D")) { ops.DuplicateSelection(); command = ViewportCommand::Move; }
		if (ContextMenu::Item("Instance", Icon::Link, "Alt+D")) { ops.InstanceSelection(); command = ViewportCommand::Move; }
		if (ContextMenu::Item("Duplicate in Place", Icon::Duplicate, "Ctrl+D")) ops.DuplicateSelection();
		if (ContextMenu::Item("Create Prefab", Icon::AssetPrefab)) ops.CreatePrefab(active);

		ContextMenu::Section("ORGANIZE");
		if (ContextMenu::BeginSubmenu("Parent", Icon::Hierarchy)) {
			if (ContextMenu::Item("To Active", Icon::Hierarchy, nullptr, count > 1)) {
				std::vector<Entity> others;
				for (Entity e : selection.GetTopLevel()) if (e != active) others.push_back(e);
				ops.Parent(others, active);
			}
			if (ContextMenu::Item("Clear Parent", Icon::Close)) ops.ParentSelectionTo({});
			if (ContextMenu::Item("Select Children", Icon::Child)) ops.SelectChildren();
			ContextMenu::EndSubmenu();
		}
		if (ContextMenu::Item("Group", Icon::EntityGroup, "Ctrl+G")) ops.GroupSelection();
		if (active.HasComponent<GroupComponent>() && ContextMenu::Item("Ungroup", Icon::EntityGroup, "Alt+G")) ops.Ungroup(active);
		if (ContextMenu::BeginSubmenu("Reset Transform", Icon::Refresh)) {
			if (ContextMenu::Item("Location", Icon::Move)) ops.ResetTransforms(true, false, false);
			if (ContextMenu::Item("Rotation", Icon::Rotate)) ops.ResetTransforms(false, true, false);
			if (ContextMenu::Item("Scale", Icon::Scale)) ops.ResetTransforms(false, false, true);
			if (ContextMenu::Item("All", Icon::Refresh)) ops.ResetTransforms(true, true, true);
			ContextMenu::EndSubmenu();
		}

		ImGui::Separator();
		if (ContextMenu::DangerItem("Delete", Icon::Trash, "X")) ops.DeleteSelection();
		if (ContextMenu::DangerItem("Delete Hierarchy", Icon::Trash)) ops.DeleteSelectionWithChildren();
		return command;
	}

}
