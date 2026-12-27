#include "stpch.h"
#include "ViewportContextMenu.h"
#include "SurfacePick.h"

#include "Editor/Selection/EntitySelection.h"
#include "Editor/Entities/EntityOperations.h"
#include "Editor/Entities/EntityCreateMenu.h"
#include "Editor/Entities/EntityIcons.h"
#include "Editor/Entities/JointSetup.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"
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

	void ViewportContextMenu::Open(Entity hovered, EntitySelection& selection, const ViewportProjection& projection, Scene* scene) {
		// New entities land on what is under the mouse, else on the ground (or in front of the camera)
		m_PlaceFacing.reset();
		if (scene) {
			const auto ray = projection.ScreenToRay(ToVec2(ImGui::GetMousePos()));
			if (const auto hit = SurfacePick::Pick(*scene, ray)) {
				m_PlaceAt = hit->Point;
				m_PlaceFacing = glm::dot(hit->Normal, ray.Direction) > 0.0f ? -hit->Normal : hit->Normal;
			}
			else m_PlaceAt = SurfacePick::PickOrGround(*scene, projection, ToVec2(ImGui::GetMousePos()), 0.0f);
		}
		m_OnEntity = static_cast<bool>(hovered);
		if (m_OnEntity) {
			// The menu works on the selection; right-clicking outside of it selects the entity
			if (!selection.Contains(hovered)) selection.Select(hovered);
			ImGui::OpenPopup(kEntityMenu);
			m_Open = true;
			return;
		}
		ImGui::OpenPopup(kAddMenu);
		m_Open = true;
	}

	ViewportCommand ViewportContextMenu::Draw(const Ref<Scene>& scene, EntitySelection& selection, EntityOperations& ops) {
		ViewportCommand command = ViewportCommand::None;
		m_Open = false;
		if (!scene) return command;

		if (UI::PickerMenu::Begin(kAddMenu)) {
			m_Open = true;
			EntityCreateMenu::Draw(*scene, selection, ops, m_PlaceAt, m_PlaceFacing);
			UI::PickerMenu::End();
		}

		if (!ContextMenu::Begin(kEntityMenu)) return command;
		m_Open = true;
		selection.Validate();
		if (selection.IsEmpty()) { ImGui::CloseCurrentPopup(); ContextMenu::End(); return command; }
		command = DrawEntityMenu(selection, ops);
		ContextMenu::End();
		if (m_CreateHere) { m_CreateHere = false; ImGui::OpenPopup(kAddMenu); }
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
		if (ContextMenu::Item("Create Here...", Icon::Plus)) m_CreateHere = true;
		ImGui::SetItemTooltip("Something new where the mouse was, on this surface: a decal, a light, another object");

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
		if (ContextMenu::BeginSubmenu(count > 1 ? "Join to Active" : "Join to World", Icon::Link)) {
			// (what is selected hangs from the active one, that stays where it is)
			const std::vector<Entity> all = selection.GetTopLevel();
			for (const JointSetup::Kind& kind : JointSetup::Kinds()) {
				if (ContextMenu::Item(kind.Name, Icon::Link)) {
					if (count == 1) JointSetup::Join(*ops.GetContext(), active, {}, kind.Type);
					else {
						Entity last;
						for (Entity e : all) if (e != active) { JointSetup::Join(*ops.GetContext(), e, active, kind.Type); last = e; }
						if (last) selection.Select(last);
					}
				}
				ImGui::SetItemTooltip("%s", kind.Help);
			}
			if (count > 2) {
				ImGui::Separator();
				if (ContextMenu::Item("Chain", Icon::Link)) JointSetup::Chain(*ops.GetContext(), all, active);
				ImGui::SetItemTooltip("Each to the one that is nearest, from the active one on: links, planks of a bridge");
			}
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
