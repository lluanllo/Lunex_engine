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

		// What each element looks like, in a few strokes. `a` to `b`: the picture; `line` and `fill`: its colours
		void DrawPicture(ImDrawList* dl, const std::string& kind, ImVec2 a, ImVec2 b, ImU32 line, ImU32 fill) {
			const float w = b.x - a.x, h = b.y - a.y;
			const auto at = [&](float x, float y) { return ImVec2(a.x + w * x, a.y + h * y); };
			const auto box = [&](float x0, float y0, float x1, float y1, bool filled, float round = 2.0f) {
				if (filled) dl->AddRectFilled(at(x0, y0), at(x1, y1), fill, round); else dl->AddRect(at(x0, y0), at(x1, y1), line, round, 0, 1.4f);
			};
			const auto text = [&](float x0, float x1, float y) { dl->AddLine(at(x0, y), at(x1, y), line, 1.8f); };
			if (kind == "Canvas") { box(0, 0, 1, 1, false); for (float x : { 0.0f, 1.0f }) for (float y : { 0.0f, 1.0f }) dl->AddCircleFilled(at(x, y), 2.2f, line); }
			else if (kind == "Panel") { box(0, 0, 1, 1, true); box(0, 0, 1, 1, false); }
			else if (kind == "Text") { text(0.0f, 1.0f, 0.2f); text(0.0f, 0.8f, 0.5f); text(0.0f, 0.55f, 0.8f); }
			else if (kind == "Image") { box(0, 0, 1, 1, false); dl->AddTriangleFilled(at(0.1f, 0.88f), at(0.42f, 0.35f), at(0.75f, 0.88f), fill); dl->AddCircleFilled(at(0.76f, 0.3f), h * 0.11f, line); }
			else if (kind == "Button") { box(0, 0.22f, 1, 0.78f, true, 4.0f); box(0, 0.22f, 1, 0.78f, false, 4.0f); text(0.3f, 0.7f, 0.5f); }
			else if (kind == "Toggle") { box(0, 0.25f, 0.34f, 0.75f, false); dl->AddLine(at(0.07f, 0.5f), at(0.15f, 0.64f), line, 1.8f); dl->AddLine(at(0.15f, 0.64f), at(0.28f, 0.36f), line, 1.8f); text(0.5f, 1.0f, 0.5f); }
			else if (kind == "Slider") { dl->AddLine(at(0, 0.5f), at(1, 0.5f), fill, 3.0f); dl->AddLine(at(0, 0.5f), at(0.6f, 0.5f), line, 3.0f); dl->AddCircleFilled(at(0.6f, 0.5f), h * 0.17f, line); }
			else if (kind == "Progress Bar") { box(0, 0.32f, 1, 0.68f, false, 3.0f); dl->AddRectFilled(at(0.04f, 0.42f), at(0.6f, 0.58f), line, 1.0f); }
			else if (kind == "Input Field") { box(0, 0.22f, 1, 0.78f, false); dl->AddLine(at(0.14f, 0.36f), at(0.14f, 0.64f), line, 1.6f); dl->AddLine(at(0.24f, 0.5f), at(0.6f, 0.5f), fill, 2.0f); }
			else if (kind == "Dropdown") { box(0, 0.22f, 1, 0.78f, false); text(0.12f, 0.55f, 0.5f); dl->AddTriangleFilled(at(0.72f, 0.42f), at(0.9f, 0.42f), at(0.81f, 0.62f), line); }
			else if (kind == "Scroll View") { box(0, 0, 1, 1, false); for (float y : { 0.24f, 0.5f, 0.76f }) dl->AddLine(at(0.12f, y), at(0.68f, y), fill, 2.4f); dl->AddLine(at(0.87f, 0.14f), at(0.87f, 0.5f), line, 2.4f); }
			else if (kind == "Main Menu") { text(0.0f, 0.7f, 0.1f); for (float y : { 0.3f, 0.56f, 0.82f }) box(0, y, 0.55f, y + 0.18f, true, 1.0f); }
			else if (kind == "Options Menu") { box(0, 0, 1, 1, false); for (float y : { 0.26f, 0.5f, 0.74f }) { dl->AddLine(at(0.1f, y), at(0.4f, y), fill, 2.0f); text(0.55f, 0.9f, y); } }
			else if (kind == "Dialog") { box(0, 0.1f, 1, 0.9f, false); dl->AddLine(at(0.14f, 0.36f), at(0.86f, 0.36f), fill, 2.0f); box(0.5f, 0.6f, 0.88f, 0.76f, true, 1.0f); }
			else if (kind == "HUD") { box(0, 0, 1, 1, false); dl->AddLine(at(0.08f, 0.86f), at(0.44f, 0.86f), line, 2.6f); dl->AddCircle(at(0.84f, 0.24f), h * 0.12f, line, 0, 1.4f); dl->AddLine(at(0.76f, 0.86f), at(0.92f, 0.86f), fill, 2.6f); }
			else if (kind == "Inventory") { for (int x = 0; x < 3; x++) for (int y = 0; y < 2; y++) box(x * 0.35f, 0.08f + y * 0.46f, x * 0.35f + 0.29f, 0.46f + y * 0.46f, x == 0 && y == 0, 1.0f), box(x * 0.35f, 0.08f + y * 0.46f, x * 0.35f + 0.29f, 0.46f + y * 0.46f, false, 1.0f); }
			else if (kind == "Name Tag") { box(0.05f, 0.05f, 0.95f, 0.42f, true, 3.0f); text(0.2f, 0.8f, 0.235f); dl->AddCircle(at(0.5f, 0.78f), h * 0.17f, line, 0, 1.4f); }
			else box(0, 0, 1, 1, false);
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
		constexpr int kColumns = 3;
		constexpr float kGap = 4.0f;
		const float width = (ImGui::GetContentRegionAvail().x - kGap * (kColumns - 1)) / kColumns, line = ImGui::GetTextLineHeight(), height = line * 2.2f + 14.0f;
		const ImU32 ink = ImGui::GetColorU32(UI::Colors::Primary().ToImVec4()), faint = ImGui::GetColorU32(UI::Colors::Primary().WithAlpha(0.35f).ToImVec4());
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(kGap, kGap));
		bool templates = false;
		int column = 0;
		for (size_t i = 0; i < InterfaceElements::Kinds().size(); i++) {
			const auto& kind = InterfaceElements::Kinds()[i];
			if (kind.Template && !templates) {
				templates = true;
				column = 0;
				ImGui::TextDisabled("Ready Made");
			}
			if (column++ % kColumns) ImGui::SameLine();
			ImGui::PushID(static_cast<int>(i));
			const ImVec2 at = ImGui::GetCursorScreenPos();
			ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 1.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f, 4.0f));
			if (ImGui::Button(kind.Name, ImVec2(width, height))) CreateAt(i, nullptr);
			ImGui::PopStyleVar(2);
			const float pictured = line * 1.8f;
			DrawPicture(ImGui::GetWindowDrawList(), kind.Name, ImVec2(at.x + (width - pictured) * 0.5f, at.y + 7.0f), ImVec2(at.x + (width + pictured) * 0.5f, at.y + 6.0f + line * 1.1f), ink, faint);
			if (ImGui::IsItemHovered() && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) ImGui::SetTooltip("%s\nClick, or drag it to the canvas", kind.Description);
			if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoHoldToOpenOthers)) {
				ImGui::SetDragDropPayload("UI_ELEMENT_KIND", &i, sizeof(i));
				ImGui::TextUnformatted(kind.Name);
				ImGui::EndDragDropSource();
			}
			ImGui::PopID();
		}
		ImGui::PopStyleVar();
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
