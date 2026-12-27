#include "stpch.h"
#include "Panels/UIEditorPanel.h"

#include "Editor/Entities/EntityOperations.h"
#include "Editor/Selection/EntitySelection.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Systems/UISystem.h"
#include "UI/Icons/Icons.h"
#include "UI/UICore.h"

#include "UI/Controls/ContextMenu.h"
#include <imgui.h>

#include <algorithm>

// UI editor: what can be added and the tree of elements

namespace Lunex {

	namespace {
		bool IsElement(Entity e) { return e && e.HasComponent<UIElementComponent>(); }
		int OrderOf(Entity e) { return IsElement(e) ? e.GetComponent<UIElementComponent>().Order : e.GetComponent<UICanvasComponent>().Order; }
		size_t PlaceIn(Scene& scene, Entity e) {
			Entity parent = scene.GetParent(e);
			if (!parent) return static_cast<size_t>(static_cast<uint32_t>(e));
			const auto& ids = parent.GetComponent<RelationshipComponent>().ChildrenIDs;
			return static_cast<size_t>(std::find(ids.begin(), ids.end(), e.GetUUID()) - ids.begin());
		}

		// In the order they are drawn
		void Sort(Scene& scene, std::vector<Entity>& list) {
			std::sort(list.begin(), list.end(), [&](Entity a, Entity b) {
				const int oa = OrderOf(a), ob = OrderOf(b);
				return oa != ob ? oa < ob : PlaceIn(scene, a) < PlaceIn(scene, b);
			});
		}
	}

	void UIEditorPanel::DrawPalette() {
		ImGui::BeginDisabled(!m_Editing || m_Preview);
		const float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
		bool templates = false;
		int column = 0;
		for (size_t i = 0; i < InterfaceElements::Kinds().size(); i++) {
			const auto& kind = InterfaceElements::Kinds()[i];
			if (kind.Template && !templates) {
				templates = true;
				column = 0;
				ImGui::TextDisabled("Ready made");
			}
			if (column++ % 2) ImGui::SameLine();
			ImGui::PushID(static_cast<int>(i));
			if (ImGui::Button(kind.Name, ImVec2(width, 0.0f))) CreateAt(i, nullptr);
			if (ImGui::IsItemHovered() && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) ImGui::SetTooltip("%s\nClick, or drag it to the canvas", kind.Description);
			if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoHoldToOpenOthers)) {
				ImGui::SetDragDropPayload("UI_ELEMENT_KIND", &i, sizeof(i));
				ImGui::TextUnformatted(kind.Name);
				ImGui::EndDragDropSource();
			}
			ImGui::PopID();
		}
		ImGui::EndDisabled();
	}

	// On a point of the canvas (in the box that is there), or in what is selected
	void UIEditorPanel::CreateAt(size_t kind, const glm::vec2* screen) {
		Entity parent;
		if (screen) {
			for (Entity e = UISystem::Pick(*m_Scene, *screen); IsElement(e); e = m_Scene->GetParent(e)) {
				const auto type = e.GetComponent<UIElementComponent>().Type;
				if (type == UIElementComponent::ElementType::Panel || type == UIElementComponent::ElementType::ScrollView) { parent = e; break; }
			}
		}
		else parent = m_Selection.GetActive();
		if (parent && !InterfaceElements::IsInterface(parent)) parent = {};
		if (!parent)   // the canvas of the scene, when there is one on the screen
			for (auto h : m_Scene->GetAllEntitiesWith<UICanvasComponent>()) {
				Entity canvas{ h, m_Scene.get() };
				if (canvas.GetComponent<UICanvasComponent>().Space == UICanvasComponent::SpaceType::Screen) { parent = canvas; break; }
			}
		Entity created = InterfaceElements::Create(*m_Scene, m_Operations, kind, parent);
		if (!created) return;
		m_Selection.Select(created);
		if (!screen || !IsElement(created) || InterfaceGizmo::IsInContainer(*m_Scene, created)) return;
		auto& e = created.GetComponent<UIElementComponent>();
		if (e.Anchor != UIElementComponent::AnchorPreset::Center) return;
		// With its middle under the mouse
		glm::vec4 box;
		float unit = 1.0f;
		if (IsElement(parent)) {
			const auto& p = parent.GetComponent<UIElementComponent>();
			box = p.Rect;
			unit = p.UnitScale;
		}
		else {
			const UIElementComponent* any = nullptr;   // an element of the same canvas knows its place
			for (auto h : m_Scene->GetAllEntitiesWith<UIElementComponent>()) {
				Entity other{ h, m_Scene.get() };
				if (other != created && m_Scene->GetParent(other) == parent && other.GetComponent<UIElementComponent>().DrawIndex >= 0) { any = &other.GetComponent<UIElementComponent>(); break; }
			}
			if (!any) return;
			box = any->ParentRect;
			unit = any->UnitScale;
		}
		e.Position = glm::round((*screen - glm::vec2(box.x + box.z * 0.5f, box.y + box.w * 0.5f)) / std::max(unit, 1e-4f));
	}

	// ============================================================================
	// TREE
	// ============================================================================

	void UIEditorPanel::DrawTree() {
		std::vector<Entity> all, roots;
		for (auto h : m_Scene->GetAllEntitiesWith<TagComponent>()) {
			Entity e{ h, m_Scene.get() };
			if (InterfaceElements::IsInterface(e)) all.push_back(e);
		}
		for (Entity e : all) if (!InterfaceElements::IsInterface(m_Scene->GetParent(e))) roots.push_back(e);
		Sort(*m_Scene, roots);
		ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 14.0f);
		for (Entity e : roots) DrawNode(e, all);
		ImGui::PopStyleVar();
		// Dropped on nothing: out of its parent
		ImGui::Dummy(ImVec2(std::max(ImGui::GetContentRegionAvail().x, 1.0f), 24.0f));
		if (m_Editing && ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(UI::PAYLOAD_ENTITY_NODE)) {
				Entity dropped = *static_cast<const Entity*>(payload->Data);
				if (InterfaceElements::IsInterface(dropped)) m_Scene->RemoveParent(dropped);
			}
			ImGui::EndDragDropTarget();
		}
	}

	void UIEditorPanel::DrawNode(Entity entity, const std::vector<Entity>& all) {
		std::vector<Entity> children;
		for (Entity e : all) if (m_Scene->GetParent(e) == entity) children.push_back(e);
		Sort(*m_Scene, children);

		const bool element = IsElement(entity);
		bool& visible = element ? entity.GetComponent<UIElementComponent>().Visible : entity.GetComponent<UICanvasComponent>().Visible;
		ImGui::PushID(static_cast<int>(static_cast<uint32_t>(entity)));
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_FramePadding;
		if (children.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
		if (m_Selection.Contains(entity)) flags |= ImGuiTreeNodeFlags_Selected;
		const bool dim = !visible || m_Scene->IsHidden(entity) || (m_Only != 0xFFFFFFFFu && m_Only != static_cast<uint32_t>(entity));
		if (dim) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		const bool open = ImGui::TreeNodeEx("##node", flags, "%s", entity.GetComponent<TagComponent>().Tag.c_str());
		if (dim) ImGui::PopStyleColor();
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) m_Selection.Click(entity, ImGui::GetIO().KeyShift, ImGui::GetIO().KeyCtrl);
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", InterfaceElements::TypeName(entity));
		if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) ImGui::OpenPopup("##nodemenu");
		if (UI::ContextMenu::Begin("##nodemenu")) {
			if (!m_Selection.Contains(entity)) m_Selection.Select(entity);
			const bool only = m_Only == static_cast<uint32_t>(entity);
			if (UI::ContextMenu::CheckItem("Show Only This", UI::Icon::Eye, only)) m_Only = only ? 0xFFFFFFFFu : static_cast<uint32_t>(entity);
			if (UI::ContextMenu::Item("Duplicate", UI::Icon::Duplicate, "Ctrl+D", m_Editing)) m_Operations.DuplicateSelection();
			if (m_Editing && UI::ContextMenu::DangerItem("Delete", UI::Icon::Trash, "Del")) m_Operations.DeleteSelectionWithChildren();
			UI::ContextMenu::End();
		}
		if (m_Editing && ImGui::BeginDragDropSource()) {
			ImGui::SetDragDropPayload(UI::PAYLOAD_ENTITY_NODE, &entity, sizeof(Entity));
			ImGui::TextUnformatted(entity.GetComponent<TagComponent>().Tag.c_str());
			ImGui::EndDragDropSource();
		}
		if (m_Editing && ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(UI::PAYLOAD_ENTITY_NODE)) {
				Entity dropped = *static_cast<const Entity*>(payload->Data);
				bool inside = false;   // not into its own children
				for (Entity e = entity; e; e = m_Scene->GetParent(e)) inside |= e == dropped;
				if (!inside && InterfaceElements::IsInterface(dropped)) m_Scene->SetParent(dropped, entity);
			}
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("UI_ELEMENT_KIND"))
				if (Entity created = InterfaceElements::Create(*m_Scene, m_Operations, *static_cast<const size_t*>(payload->Data), entity)) m_Selection.Select(created);
			ImGui::EndDragDropTarget();
		}
		ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 22.0f);
		if (UI::IconButton("##eye", UI::Icon::Eye, { .Size = 18.0f, .Tooltip = "Visible", .Color = visible ? IM_COL32(220, 220, 220, 255) : IM_COL32(90, 92, 98, 255) }) && m_Editing) visible = !visible;
		if (open) {
			// (a child may have been moved or deleted by what is above)
			for (Entity e : children) if (e.HasComponent<TagComponent>()) DrawNode(e, all);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}

	void UIEditorPanel::MoveInOrder(int step) {
		Entity active = m_Selection.GetActive();
		if (!IsElement(active)) return;
		std::vector<Entity> siblings;
		Entity parent = m_Scene->GetParent(active);
		for (auto h : m_Scene->GetAllEntitiesWith<UIElementComponent>()) {
			Entity e{ h, m_Scene.get() };
			if (m_Scene->GetParent(e) == parent) siblings.push_back(e);
		}
		Sort(*m_Scene, siblings);
		const auto at = std::find(siblings.begin(), siblings.end(), active) - siblings.begin();
		const auto to = std::clamp<std::ptrdiff_t>(at + step, 0, static_cast<std::ptrdiff_t>(siblings.size()) - 1);
		if (to == at) return;
		std::swap(siblings[static_cast<size_t>(at)], siblings[static_cast<size_t>(to)]);
		for (size_t i = 0; i < siblings.size(); i++) siblings[i].GetComponent<UIElementComponent>().Order = static_cast<int>(i);
	}

}
